#include "gui/controller.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "core/text.hpp"

namespace av::gui {

namespace {
std::string documentsFolder() {
    const char* home = std::getenv("HOME");
    return home && *home ? std::string(home) + "/Documents" : std::string();
}
}  // namespace

RunResult SwitchRunner::run(const Command& command) {
    if (simulate) {
        std::lock_guard<std::mutex> lock(mutex_);
        simulated_.push_back(formatArgv(command.argv));
        return {true, 0, {}};
    }
    return real_.run(command);
}

std::vector<std::string> SwitchRunner::takeSimulated() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    out.swap(simulated_);
    return out;
}

Controller::Controller(VoiceOptions options)
    : modelsDir_(options.modelsDir),
      assistant_(runner_, documentsFolder()),
      voice_(std::move(options)),
      levels_(kHistory, -80.0f),
      distances_(kHistory, -1.0f) {
    add(LogLine::Kind::Info, "Bienvenue. Écris une demande, ou démarre le micro et dis « Kenny ? ».");
}

void Controller::push(std::vector<float>& history, float value) {
    std::rotate(history.begin(), history.begin() + 1, history.end());
    history.back() = value;
}

void Controller::stopVoice() {
    voice_.stop();
    gate_ = VoiceGate{};
}

void Controller::launch(std::string phrase, bool fromVoice) {
    if (busy()) {
        if (fromVoice) voice_.resume();  // une demande écrite est en cours : on ignore
        return;
    }
    add(LogLine::Kind::Heard, "› " + phrase);
    jobFromVoice_ = fromVoice;
    // Le thread de travail est le seul à utiliser l'Assistant pendant la
    // tâche : l'interface refuse une nouvelle demande tant que busy().
    job_ = std::async(std::launch::async, [this, phrase = std::move(phrase), fromVoice] {
        Report report = assistant_.handle(phrase);
        if (fromVoice) {
            const std::string answer = spokenFeedback(report);
            if (!answer.empty()) runner_.run({{"/usr/bin/say", "-v", kVoice, answer}, "Dire : " + answer});
        }
        return report;
    });
}

void Controller::finishJob() {
    const Report report = job_.get();
    for (const auto& step : report.log) add(LogLine::Kind::Step, step);
    for (const auto& cmd : runner_.takeSimulated()) add(LogLine::Kind::Command, "[simulation] " + cmd);
    add(report.ok ? LogLine::Kind::Success : LogLine::Kind::Failure,
        report.ok ? "✓ fait" : "✗ non exécuté");
    if (jobFromVoice_) voice_.resume();
}

void Controller::submitText(const std::string& phrase) {
    if (normalize(phrase).empty()) return;
    launch(phrase, false);
}

void Controller::update() {
    if (job_.valid() && job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) finishJob();

    const auto phrase = voice_.poll();
    const VoiceStatus& st = voice_.status();
    if (st.message != lastMessage_) {
        lastMessage_ = st.message;
        if (!lastMessage_.empty() && lastMessage_.rfind("Entendu", 0) != 0) {
            add(st.phase == VoicePhase::Error ? LogLine::Kind::Failure : LogLine::Kind::Info, lastMessage_);
        }
    }
    const bool live = st.phase != VoicePhase::Off && st.phase != VoicePhase::Error;
    push(levels_, live ? std::max(-80.0f, st.levelDb) : -80.0f);
    // -1 : pas d'évaluation (silence) → aucune barre, pour ne pas la
    // confondre avec une distance faible.
    push(distances_, live && st.phase == VoicePhase::Sleeping ? st.distance : -1.0f);

    if (!phrase) return;
    if (!st.acoustic) {  // repli : le texte doit commencer par « Kenny »
        switch (gate_.receive(*phrase)) {
            case VoiceDecision::Ignore: voice_.resume(); return;
            case VoiceDecision::AwaitCommand: voice_.resume(); voice_.listenNow(); return;
            case VoiceDecision::Quit: stopVoice(); return;
            case VoiceDecision::Execute: break;
        }
    } else if (normalize(*phrase).find("termine la session") != std::string::npos) {
        stopVoice();
        return;
    }
    launch(*phrase, true);
}

}  // namespace av::gui
