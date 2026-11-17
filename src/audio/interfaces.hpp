#pragma once
// Interfaces de la chaîne audio — À IMPLÉMENTER (voir docs/PLAN.md).
// Elles fixent les contrats dès maintenant pour que le reste du code
// (et les tests) n'en dépende que par ces interfaces.
//
//   micro ──► AudioSource ──► WakeWordDetector ──► (déclenché)
//                                   │
//                                   ▼
//                         SpeechRecognizer ──► texte ──► Assistant::handle
//
// Format audio unique dans tout le projet : PCM mono, 16 kHz, float [-1, 1].
// 16 kHz est le format attendu par whisper.cpp et suffit pour la voix.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace av {

inline constexpr int kSampleRate = 16000;

// Fournit des blocs d'échantillons. Implémentations prévues :
//  - WavFileSource   : lit un .wav (tests et démo reproductible) ;
//  - MicrophoneSource: CoreAudio / AudioQueue (framework macOS, sans téléchargement).
class AudioSource {
public:
    virtual ~AudioSource() = default;
    // Remplit jusqu'à `count` échantillons ; renvoie le nombre lu, 0 en fin de flux.
    virtual std::size_t read(float* dst, std::size_t count) = 0;
};

// Mot d'activation « Kenny ? » : MFCC + DTW contre des enregistrements
// de référence. Reçoit le flux bloc par bloc, répond vrai quand le mot est détecté.
class WakeWordDetector {
public:
    virtual ~WakeWordDetector() = default;
    virtual bool feed(const float* samples, std::size_t count) = 0;
    virtual void reset() = 0;
};

// Transcription d'un segment de parole (prévu : whisper.cpp, modèle local).
class SpeechRecognizer {
public:
    virtual ~SpeechRecognizer() = default;
    // std::nullopt si rien d'intelligible.
    virtual std::optional<std::string> transcribe(const std::vector<float>& samples) = 0;
};

}  // namespace av
