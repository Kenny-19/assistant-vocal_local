#pragma once
// Contrôleur de l'interface (C++ pur) : relie la session vocale, le rejeu
// de fichiers, l'Assistant et le journal. L'interface (ui.cpp) ne fait
// qu'afficher son état et appeler ses méthodes.
//
// Règle d'or : la fenêtre ne doit jamais geler. Les actions (open, say,
// mkdir) et la lecture sonore du rejeu s'exécutent donc dans des threads de
// travail (std::async) ; la fenêtre continue d'afficher pendant ce temps.

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio/mac_voice.hpp"
#include "audio/voice_gate.hpp"
#include "audio/wake_word.hpp"
#include "core/assistant.hpp"
#include "dsp/ring.hpp"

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
    ~Controller();

    void update();  // à chaque image, sur le thread principal
    void submitText(const std::string& phrase);
    void startVoice();
    void stopVoice();
    void listenNow() { voice_.listenNow(); }
    void setSimulate(bool on) { runner_.simulate = on; }

    // Rejeu : un WAV passe dans le détecteur en temps réel (et sort aux
    // haut-parleurs). Démo reproductible du mot d'activation, sans micro.
    void startReplay(const std::string& path);
    bool replaying() const { return replay_ && replayPos_ < replaySamples_.size(); }
    float replayProgress() const;

    bool simulate() const { return runner_.simulate; }
    bool busy() const { return job_.valid(); }
    const VoiceStatus& voice() const { return voice_.status(); }
    const std::vector<LogLine>& log() const { return log_; }
    const dsp::Ring<float>& levels() const { return levels_; }        // dBFS
    const dsp::Ring<float>& distances() const { return distances_; }  // score, -1 = non évalué
    const std::string& modelsDir() const { return options_.modelsDir; }
    WakeAlgorithm algorithm() const { return options_.algorithm; }
    // Détecteur à « radiographier » : celui du rejeu s'il existe, sinon celui du micro.
    const ScoringWakeDetector* radiography() const;

private:
    void launch(std::string phrase, bool fromVoice);
    void finishJob();
    void updateReplay(float& level, float& distance);
    void add(LogLine::Kind kind, std::string text) { log_.push_back({kind, std::move(text)}); }

    VoiceOptions options_;
    SwitchRunner runner_;
    Assistant assistant_;
    VoiceSession voice_;
    VoiceGate gate_;
    std::future<Report> job_;
    bool jobFromVoice_ = false;
    std::string lastMessage_;
    std::vector<LogLine> log_;
    dsp::Ring<float> levels_, distances_;

    std::unique_ptr<ScoringWakeDetector> replay_;
    std::vector<float> replaySamples_;
    std::size_t replayPos_ = 0;
    std::chrono::steady_clock::time_point replayStart_;
    std::future<RunResult> replaySound_;
};

}  // namespace av::gui
