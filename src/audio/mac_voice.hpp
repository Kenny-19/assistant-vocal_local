#pragma once
// Pilote audio macOS (Objective-C++, mac_voice.mm) : la seule partie liée
// au système. Il capture le micro, le convertit en PCM 16 kHz mono et le
// donne au code C++ portable (détecteur DTW, Endpointer, Assistant).

#include <string>

#include "core/assistant.hpp"

namespace av {

struct VoiceOptions {
    std::string modelsDir = "modeles";  // gabarits « Kenny » (+ seuil.txt)
    bool strictLocal = false;           // refuser la reconnaissance via serveurs Apple
    bool verbose = false;               // afficher niveau et distance chaque seconde
};

// Boucle vocale : « Kenny ? » (détecteur DTW) → bip → demande transcrite par
// Apple Speech → Assistant. Sans modèles, repli : le premier mot transcrit
// doit être « Kenny » (VoiceGate). « Termine la session » pour quitter.
int listenOnMac(Assistant& assistant, CommandRunner& feedback, const VoiceOptions& options);

// Enregistre `count` mots isolés dans `directory`/<prefix>_NN.wav (16 kHz,
// silence rogné). Sert à créer les modèles de sa propre voix.
int recordOnMac(const std::string& directory, int count, const std::string& prefix);

}  // namespace av
