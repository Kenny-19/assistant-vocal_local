#pragma once
// Détection du mot d'activation « Kenny » par comparaison de gabarits.
//
// Gabarits : quelques enregistrements de « Kenny » (modeles/*.wav), rognés
// (trimSilence) puis convertis en MFCC.
//
// Deux algorithmes, mêmes entrées, même interface :
//
//  v2 — StreamingWakeDetector (par défaut) : DTW EN FLUX (voir
//       dsp/stream_dtw.hpp). Chaque trame met à jour une colonne par gabarit :
//       O(ΣT) par trame, décision toutes les 10 ms, durée du mot libre.
//
//  v1 — SlidingWakeDetector (référence, pour comparer) : toutes les 50 ms,
//       3 fenêtres de longueurs devinées × chaque gabarit, CMN, DTW à bande.
//       O(K · 3 · T · bande) toutes les 5 trames.
//
// Garde-fou commun : un segment qui ne dépasse pas le bruit de fond (estimé
// en continu, NoiseFloor) n'est jamais accepté.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/interfaces.hpp"
#include "dsp/dtw.hpp"
#include "dsp/mfcc.hpp"
#include "dsp/ring.hpp"
#include "dsp/stream_dtw.hpp"
#include "dsp/vad.hpp"

namespace av {

enum class WakeAlgorithm { Streaming, Sliding };

struct WakeWordConfig {
    WakeAlgorithm algorithm = WakeAlgorithm::Streaming;
    float threshold = 2.2f;          // remplacé par le fichier de seuil (--calibrer)
    float minLevelDb = -50.0f;       // niveau moyen minimal absolu du segment
    float marginDb = 8.0f;           // et au moins bruit de fond + marge
    // v2 : durée acceptée du segment, en fraction de la durée du gabarit.
    float minStretch = 0.5f;
    float maxStretch = 2.0f;
    std::size_t confirmFrames = 4;   // attend jusqu'à 40 ms le creux du score
    // v1 :
    std::size_t evaluateEvery = 5;   // trames entre deux évaluations (50 ms)
    float bandRatio = 0.25f;         // bande DTW = 25 % de la longueur du gabarit
    std::vector<float> scales{0.85f, 1.0f, 1.2f};
};

const char* algorithmName(WakeAlgorithm algorithm);           // "flux" / "fenetres"
std::optional<WakeAlgorithm> parseAlgorithm(const std::string& name);
// Fichier de seuil propre à chaque algorithme (les échelles diffèrent).
std::string thresholdFile(const std::string& directory, WakeAlgorithm algorithm);

// Gabarit à partir d'un enregistrement brut 16 kHz : silence rogné, MFCC
// bruts (la v1 applique elle-même la CMN ; la v2 compare les MFCC bruts,
// le micro étant le même pour les modèles et l'écoute).
dsp::FeatureMatrix makeTemplate(const std::vector<float>& samples, const dsp::Mfcc& mfcc);

// Charge <dossier>/*.wav (ordre alphabétique). Lève std::runtime_error si aucun.
std::vector<dsp::FeatureMatrix> loadTemplates(const std::string& directory, const dsp::Mfcc& mfcc);

// Lit le fichier de seuil ; renvoie `fallback` s'il est absent ou illisible.
float loadThreshold(const std::string& directory, WakeAlgorithm algorithm, float fallback);

// Distance minimale de chaque gabarit aux AUTRES (validation croisée « un
// contre tous ») : mesure à quel point les « Kenny » se ressemblent entre eux.
std::vector<float> leaveOneOutDistances(const std::vector<dsp::FeatureMatrix>& templates,
                                        float bandRatio);

// Ce qu'a vu le détecteur au moment d'une détection : de quoi l'expliquer.
struct Detection {
    float score = 0.0f;
    std::size_t templateIndex = 0;
    std::size_t frames = 0;        // durée du segment reconnu (trames de 10 ms)
    dsp::Alignment alignment;      // gabarit × segment, chemin optimal (v2)
};

// Interface commune aux deux algorithmes.
class ScoringWakeDetector : public WakeWordDetector {
public:
    // Meilleur score de la dernière trame évaluée (+inf si rien d'évalué).
    float lastDistance() const { return lastDistance_; }
    // Plus petit score vu depuis le dernier reset() (diagnostic, calibrage).
    float bestDistance() const { return bestDistance_; }
    float threshold() const { return config_.threshold; }
    float noiseDb() const { return noise_.value(); }
    const std::optional<Detection>& lastDetection() const { return detection_; }
    // Énergies Mel log des dernières trames (spectrogramme de l'interface).
    const dsp::FrameRing& melHistory() const { return mel_; }
    std::size_t templateCount() const { return templateCount_; }

protected:
    ScoringWakeDetector(WakeWordConfig config, std::size_t templateCount);
    // Calcule MFCC + niveau des trames complètes et appelle onFrame pour
    // chacune ; s'arrête dès que onFrame renvoie vrai (détection).
    template <class OnFrame>
    bool forEachFrame(const float* samples, std::size_t count, OnFrame onFrame);
    void forgetPending() { pending_.clear(); }
    bool loudEnough(float meanLevel) const {
        return meanLevel >= std::max(config_.minLevelDb, noise_.value() + config_.marginDb);
    }

    dsp::Mfcc mfcc_;
    WakeWordConfig config_;
    dsp::NoiseFloor noise_;  // conservé par reset() : c'est la pièce, pas le mot
    float lastDistance_;
    float bestDistance_;
    std::optional<Detection> detection_;

private:
    std::vector<float> pending_;  // échantillons d'une trame incomplète
    std::vector<float> row_, melRow_;
    dsp::FrameRing mel_;
    std::size_t templateCount_;
};

// v2 : DTW en flux.
class StreamingWakeDetector final : public ScoringWakeDetector {
public:
    StreamingWakeDetector(std::vector<dsp::FeatureMatrix> templates, WakeWordConfig config = {});
    bool feed(const float* samples, std::size_t count) override;
    void reset() override;

private:
    struct Candidate {
        float score;
        std::size_t templateIndex, start, end;  // trames absolues [start, end]
    };
    bool onFrame(const float* features, float level);
    void fire(const Candidate& c);

    std::vector<dsp::StreamingDtw> matchers_;
    dsp::FrameRing features_;       // MFCC bruts récents (pour l'alignement affiché)
    std::vector<double> levelSums_; // sommes cumulées des niveaux (circulaire) : moyenne O(1)
    std::size_t frame_ = 0;         // compteur absolu de trames
    std::optional<Candidate> pendingHit_;
    std::size_t sincePending_ = 0;
};

// v1 : fenêtres glissantes (référence).
class SlidingWakeDetector final : public ScoringWakeDetector {
public:
    SlidingWakeDetector(std::vector<dsp::FeatureMatrix> templates, WakeWordConfig config = {});
    bool feed(const float* samples, std::size_t count) override;
    void reset() override;

private:
    bool evaluate();

    std::vector<dsp::FeatureMatrix> templates_;  // avec CMN
    std::size_t maxFrames_ = 0;
    dsp::FrameRing history_;
    dsp::Ring<float> levels_;
    std::size_t framesSinceEval_ = 0;
};

// Fabrique : l'algorithme est choisi par config.algorithm.
std::unique_ptr<ScoringWakeDetector> makeDetector(std::vector<dsp::FeatureMatrix> templates,
                                                  const WakeWordConfig& config);

}  // namespace av
