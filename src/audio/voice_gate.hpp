#pragma once

#include "core/intent.hpp"
#include "core/text.hpp"

namespace av {

enum class VoiceDecision { Ignore, AwaitCommand, Execute, Quit };

// Chaque appel correspond à une fenêtre de capture terminée, silence compris.
class VoiceGate {
public:
    VoiceDecision receive(std::string_view phrase) {
        const auto text = normalize(phrase);
        if (text == kWakeWord) {
            armed_ = true;
            return VoiceDecision::AwaitCommand;
        }
        const bool activated = armed_ || startsWithWord(text, kWakeWord);
        armed_ = false;
        if (text.empty() || !activated) return VoiceDecision::Ignore;
        if (text == "kenny termine la session" || text == "termine la session") {
            return VoiceDecision::Quit;
        }
        return VoiceDecision::Execute;
    }

private:
    bool armed_ = false;
};

}  // namespace av
