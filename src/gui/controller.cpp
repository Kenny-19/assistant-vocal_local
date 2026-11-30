#include "gui/controller.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "audio/wav_file_source.hpp"
#include "core/text.hpp"
#include "dsp/vad.hpp"

namespace av::gui {

namespace {

constexpr std::size_t kBlock = 160;  // 10 ms, comme le micro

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
    : options_(options),
      assistant_(runner_, documentsFolder()),
      voice_(std::move(options)),
      levels_(kHistory, -80.0f),
      distances_(kHistory, -1.0f) {
    add(LogLine::Kind::Info, "Bienvenue. Écris une demande, démarre le micro et dis « Kenny ? », "
                             "ou rejoue un fichier WAV.");
}

Controller::~Controller() {
    // Les threads de travail utilisent l'Assistant et l'exécuteur : on les
    // attend avant que ces objets ne soient détruits.
    if (job_.valid()) job_.wait();
    if (replaySound_.valid()) replaySound_.wait();
}

void Controller::startVoice() {
    if (replaying()) return;
    replay_.reset();  // la radiographie suit désormais le micro
    voice_.start();
}

void Controller::stopVoice() {
    voice_.stop();
    gate_ = VoiceGate{};
}

const ScoringWakeDetector* Controller::radiography() const {
    return replay_ ? replay_.get() : voice_.detector();
}

float Controller::replayProgress() const {
    return replaySamples_.empty() ? 0.0f
                                  : static_cast<float>(replayPos_) / static_cast<float>(replaySamples_.size());
}

void Controller::startReplay(const std::string& path) {
    if (replaying()) return;
    stopVoice();
    try {
        dsp::Mfcc mfcc;
        WakeWordConfig config;
        config.algorithm = options_.algorithm;
        if (config.algorithm == WakeAlgorithm::Sliding) config.threshold = 1.5f;
        config.threshold = loadThreshold(options_.modelsDir, config.algorithm, config.threshold);
        replay_ = makeDetector(loadTemplates(options_.modelsDir, mfcc), config);
        // 0,5 s de silence avant et après : comme au micro, le mot n'est pas collé au bord.
        replaySamples_.assign(kSampleRate / 2, 0.0f);
        const auto wav = readWav(path);
        replaySamples_.insert(replaySamples_.end(), wav.begin(), wav.end());
        replaySamples_.insert(replaySamples_.end(), kSampleRate / 2, 0.0f);
    } catch (const std::exception& e) {
        replay_.reset();
        add(LogLine::Kind::Failure, std::string("Rejeu impossible : ") + e.what());
        return;
    }
    replayPos_ = 0;
    replayStart_ = std::chrono::steady_clock::now();
    add(LogLine::Kind::Info, "Rejeu de " + path + " (algorithme " + algorithmName(options_.algorithm) + ")…");
    // Le son sort aux haut-parleurs en parallèle (afplay bloque : thread à part).
    if (replaySound_.valid()) replaySound_.wait();
    replaySound_ = std::async(std::launch::async, [path] {
        return SpawnRunner().run({{"/usr/bin/afplay", path}, "lecture"});
    });
}

void Controller::updateReplay(float& level, float& distance) {
    // On injecte exactement l'audio « déjà joué » depuis le début du rejeu :
    // le détecteur voit le fichier au rythme réel, par blocs de 10 ms.
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - replayStart_).count();
    const auto target = std::min(replaySamples_.size(),
                                 static_cast<std::size_t>(elapsed * kSampleRate) + kSampleRate / 2);
    // (le décalage de 0,5 s compense le silence ajouté avant le son joué)
    const std::size_t from = replayPos_;
    while (replayPos_ + kBlock <= target) {
        if (replay_->feed(&replaySamples_[replayPos_], kBlock)) {
            const Detection& d = *replay_->lastDetection();
            char text[160];
            std::snprintf(text, sizeof text,
                          "« Kenny » détecté à %.2f s : score %.2f < seuil %.2f, modèle n° %zu, mot de %zu ms",
                          static_cast<double>(replayPos_) / kSampleRate - 0.5, static_cast<double>(d.score),
                          static_cast<double>(replay_->threshold()), d.templateIndex + 1, d.frames * 10);
            add(LogLine::Kind::Success, text);
        }
        replayPos_ += kBlock;
    }
    if (replayPos_ > from) level = dsp::levelDb(&replaySamples_[from], replayPos_ - from);
    const float last = replay_->lastDistance();
    distance = std::isfinite(last) ? last : -1.0f;
    if (replayPos_ + kBlock > replaySamples_.size() && replayPos_ < replaySamples_.size()) {
        replayPos_ = replaySamples_.size();
        add(LogLine::Kind::Info, replay_->lastDetection() ? "Rejeu terminé." : "Rejeu terminé : aucun « Kenny ».");
    }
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

    float level = -80.0f, distance = -1.0f;
    if (replaying()) {
        updateReplay(level, distance);
        levels_.push(std::max(-80.0f, level));
        distances_.push(distance);
        return;
    }

    const auto phrase = voice_.poll();
    const VoiceStatus& st = voice_.status();
    if (st.message != lastMessage_) {
        lastMessage_ = st.message;
        if (!lastMessage_.empty() && lastMessage_.rfind("Entendu", 0) != 0) {
            add(st.phase == VoicePhase::Error ? LogLine::Kind::Failure : LogLine::Kind::Info, lastMessage_);
        }
    }
    const bool live = st.phase != VoicePhase::Off && st.phase != VoicePhase::Error;
    levels_.push(live ? std::max(-80.0f, st.levelDb) : -80.0f);
    // -1 : pas d'évaluation (silence) → aucune barre, pour ne pas la
    // confondre avec un score faible.
    distances_.push(live && st.phase == VoicePhase::Sleeping ? st.distance : -1.0f);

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
