#pragma once
// Détection d'activité vocale (VAD) par l'énergie, avec seuils ADAPTATIFS :
// on estime en continu le bruit de fond, et on appelle « parole » ce qui le
// dépasse d'une marge. Un seuil fixe (ex. -42 dBFS) échoue dès que la pièce
// est bruyante (ventilateur, conversation) : mesuré pendant le développement.
//
// Usages :
//  - trimSilence : rogner les enregistrements de référence « Kenny » ;
//  - Endpointer  : savoir quand l'utilisateur a fini sa demande ;
//  - NoiseFloor  : aussi utilisé par le détecteur de mot d'activation.

#include <cstddef>
#include <vector>

namespace av::dsp {

// Niveau moyen d'un bloc en dBFS (0 dB = pleine échelle ; silence ≈ -60).
float levelDb(const float* samples, std::size_t count);

// Estimation du bruit de fond, trame par trame (10 ms) : descend vite quand
// le niveau baisse, monte lentement (≈ 2 s) quand il augmente. Ainsi la
// parole, brève, ne fait pas monter l'estimation, mais un bruit qui dure, si.
class NoiseFloor {
public:
    float update(float frameDb);
    // Point de départ connu (au lieu de la première trame, qui peut déjà être
    // de la parole) : l'estimation remonte ensuite d'elle-même vers le vrai bruit.
    void seed(float db) { floor_ = db; initialized_ = true; }
    float value() const { return floor_; }
    bool initialized() const { return initialized_; }
    void reset() { initialized_ = false; }

private:
    float floor_ = -90.0f;
    bool initialized_ = false;
};

// Garde la zone parlée : trames de 10 ms au-dessus de max(pic - 25 dB,
// bruit + 8 dB), où bruit = 10e centile des niveaux ; 50 ms de marge de
// chaque côté. Vide si tout est silence (pic < -55 dBFS).
std::vector<float> trimSilence(const std::vector<float>& samples, int sampleRate = 16000);

struct EndpointConfig {
    int sampleRate = 16000;
    float minSpeechDb = -50.0f;   // plancher absolu : en dessous, jamais de la parole
    float marginDb = 10.0f;       // parole = bruit de fond + marge
    int calibrationMs = 150;      // début : on écoute le bruit avant de décider
    int silenceToEndMs = 800;     // silence qui termine la demande
    int noSpeechTimeoutMs = 5000; // personne ne parle : abandon
    int maxSpeechMs = 8000;       // demande trop longue : on coupe
};

// Machine à états : Waiting → Speaking → Done, ou Waiting → Timeout.
class Endpointer {
public:
    enum class State { Waiting, Speaking, Done, Timeout };

    explicit Endpointer(EndpointConfig config = {});
    State feed(const float* samples, std::size_t count);
    State state() const { return state_; }
    float noiseDb() const { return noise_.value(); }
    void reset();

private:
    EndpointConfig config_;
    NoiseFloor noise_;
    std::vector<float> pending_;  // échantillons d'une trame de 10 ms incomplète
    State state_ = State::Waiting;
    int elapsedMs_ = 0;
    int speechMs_ = 0;
    int silenceMs_ = 0;
};

}  // namespace av::dsp
