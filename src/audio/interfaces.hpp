#pragma once
// Contrats de la chaîne audio : le code de calcul ne dépend que de ces
// interfaces, pas du micro. On le teste donc avec des fichiers WAV ou des
// signaux synthétiques.
//
//   micro / WAV ──► AudioSource ──► WakeWordDetector ──► (déclenché)
//
// Format audio unique dans tout le projet : PCM mono, 16 kHz, float [-1, 1].
// 16 kHz suffit pour la voix (jusqu'à 8 kHz) et divise le calcul par trois
// par rapport à 48 kHz.
//
// La transcription de la demande (Apple Speech) n'a pas d'interface C++ :
// elle vit dans mac_voice.mm, seule partie liée au système.

#include <cstddef>

namespace av {

inline constexpr int kSampleRate = 16000;

// Fournit des blocs d'échantillons (WavFileSource pour les fichiers).
class AudioSource {
public:
    virtual ~AudioSource() = default;
    // Remplit jusqu'à `count` échantillons ; renvoie le nombre lu, 0 en fin de flux.
    virtual std::size_t read(float* dst, std::size_t count) = 0;
};

// Mot d'activation : reçoit le flux bloc par bloc, répond vrai quand le mot
// est détecté (StreamingWakeDetector, SlidingWakeDetector : MFCC + DTW).
class WakeWordDetector {
public:
    virtual ~WakeWordDetector() = default;
    virtual bool feed(const float* samples, std::size_t count) = 0;
    virtual void reset() = 0;
};

}  // namespace av
