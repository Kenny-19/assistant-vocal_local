#pragma once
// Pilote audio macOS (Objective-C++, mac_voice.mm) : la seule partie liée
// au système. Il capture le micro, le convertit en PCM 16 kHz mono et le
// donne au code C++ portable (détecteur DTW, Endpointer, Assistant).
//
// Cet en-tête est du C++ pur (idiome « pimpl » : les objets Objective-C
// restent cachés dans le .mm), donc utilisable depuis l'interface C++.

#include <memory>
#include <optional>
#include <string>

#include "audio/wake_word.hpp"
#include "core/assistant.hpp"

namespace av {

struct VoiceOptions {
    std::string modelsDir = "modeles";  // gabarits « Kenny » (+ seuil.txt)
    WakeAlgorithm algorithm = WakeAlgorithm::Streaming;
    bool strictLocal = false;           // refuser la reconnaissance via serveurs Apple
    bool verbose = false;               // (terminal) niveau et distance chaque seconde
};

enum class VoicePhase {
    Off,           // micro arrêté
    Starting,      // autorisations en cours
    Sleeping,      // attend « Kenny »
    Listening,     // enregistre la demande (jusqu'au silence)
    Transcribing,  // attend le texte d'Apple Speech
    Busy,          // une action s'exécute : l'audio est ignoré
    Error,
};

struct VoiceStatus {
    VoicePhase phase = VoicePhase::Off;
    std::string message;            // dernier événement lisible
    float levelDb = -120.0f;        // niveau du dernier bloc audio
    float noiseDb = -120.0f;        // bruit de fond estimé
    float distance = -1.0f;         // dernière distance DTW évaluée (< 0 : aucune)
    float threshold = 0.0f;
    bool acoustic = false;          // vrai : détecteur MFCC+DTW ; faux : repli textuel
    bool onDevice = false;          // transcription locale (dictée installée)
    std::size_t templates = 0;
};

// Machine à états non bloquante : on appelle poll() souvent (à chaque image
// de l'interface, ou toutes les 20 ms dans le terminal), sur le thread
// principal. Rien n'attend : les autorisations et la transcription arrivent
// par rappels sur ce même thread.
class VoiceSession {
public:
    explicit VoiceSession(VoiceOptions options);
    ~VoiceSession();
    VoiceSession(const VoiceSession&) = delete;
    VoiceSession& operator=(const VoiceSession&) = delete;

    void start();   // demande les autorisations, charge les modèles, ouvre le micro
    void stop();

    // Une phrase transcrite quand une demande est prête. La session passe
    // alors en Busy : l'appelant traite la phrase puis appelle resume().
    std::optional<std::string> poll();
    void listenNow();  // bip + écoute de la demande, sans mot d'activation
    void resume();     // retour en veille

    const VoiceStatus& status() const;
    // Détecteur actif (nul en repli ou micro arrêté) : pour la radiographie.
    const ScoringWakeDetector* detector() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Boucle vocale du terminal (--micro). « Termine la session » pour quitter.
int listenOnMac(Assistant& assistant, CommandRunner& feedback, const VoiceOptions& options);

// Enregistre `count` mots isolés dans `directory`/<prefix>_NN.wav (16 kHz,
// silence rogné). Sert à créer les modèles de sa propre voix.
int recordOnMac(const std::string& directory, int count, const std::string& prefix);

}  // namespace av
