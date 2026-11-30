#pragma once
// Contrôleur de l'interface (C++ pur) : relie la session vocale, l'Assistant
// et le journal. L'interface (ui.cpp) ne fait qu'afficher son état et
// appeler ses méthodes.
//
// Règle d'or : la fenêtre ne doit jamais geler. Les actions (open, say,
// mkdir) s'exécutent donc dans un thread de travail (std::async) ; la
// fenêtre continue d'afficher le niveau sonore pendant ce temps.

#include <atomic>
#include <future>
#include <mutex>
#include <string>
#include <vector>

#include "audio/mac_voice.hpp"
#include "audio/voice_gate.hpp"
#include "core/assistant.hpp"

namespace av::gui {

struct LogLine {
    enum class Kind { Info, Heard, Step, Command, Success, Failure };
    Kind kind;
    std::string text;
};

// Exécuteur commutable : réel, ou simulation qui mémorise les commandes.
// Lu depuis le thread de travail, d'où l'atomique et le verrou.
class SwitchRunner final : public CommandRunner {
public:
    RunResult run(const Command& command) override;
    std::vector<std::string> takeSimulated();
    std::atomic<bool> simulate{true};

private:
    SpawnRunner real_;
    std::mutex mutex_;
    std::vector<std::string> simulated_;
};

class Controller {
public:
    static constexpr std::size_t kHistory = 240;  // ≈ 4 s à 60 images/s

    explicit Controller(VoiceOptions options);

    void update();  // à chaque image, sur le thread principal
    void submitText(const std::string& phrase);
    void startVoice() { voice_.start(); }
    void stopVoice();
    void listenNow() { voice_.listenNow(); }
    void setSimulate(bool on) { runner_.simulate = on; }

    bool simulate() const { return runner_.simulate; }
    bool busy() const { return job_.valid(); }
    const VoiceStatus& voice() const { return voice_.status(); }
    const std::vector<LogLine>& log() const { return log_; }
    const std::vector<float>& levels() const { return levels_; }      // dBFS
    const std::vector<float>& distances() const { return distances_; } // DTW, -1 = non évaluée
    const std::string& modelsDir() const { return modelsDir_; }

private:
    void launch(std::string phrase, bool fromVoice);
    void finishJob();
    void add(LogLine::Kind kind, std::string text) { log_.push_back({kind, std::move(text)}); }
    static void push(std::vector<float>& history, float value);

    std::string modelsDir_;
    SwitchRunner runner_;
    Assistant assistant_;
    VoiceSession voice_;
    VoiceGate gate_;
    std::future<Report> job_;
    bool jobFromVoice_ = false;
    std::string lastMessage_;
    std::vector<LogLine> log_;
    std::vector<float> levels_, distances_;
};

}  // namespace av::gui
