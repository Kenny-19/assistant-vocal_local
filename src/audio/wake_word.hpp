#pragma once
// Détecteur du mot d'activation « Kenny » par comparaison de gabarits.
//
// Apprentissage : quelques enregistrements de « Kenny » (modeles/*.wav),
// rognés (trimSilence), convertis en MFCC et normalisés (CMN).
//
// Détection en flux : chaque trame de 10 ms est convertie en MFCC dès
// qu'elle est complète (calcul incrémental, rien n'est recalculé). Toutes les
// `evaluateEvery` trames, on compare la fin du flux à chaque gabarit par DTW,
// avec trois longueurs de fenêtre (on parle plus ou moins vite). Si la plus
// petite distance passe sous `threshold`, c'est « Kenny ».
//
// Garde-fou : une fenêtre qui ne dépasse pas le bruit de fond (estimé en
// continu, NoiseFloor) n'est pas évaluée. Sans cela, la CMN « gonfle » le
// bruit et provoque de fausses détections ; et on économise le CPU quand
// personne ne parle.

#include <string>
#include <vector>

#include "audio/interfaces.hpp"
#include "dsp/mfcc.hpp"
#include "dsp/vad.hpp"

namespace av {

struct WakeWordConfig {
    float threshold = 1.5f;             // remplacé par <modèles>/seuil.txt (make demo, --calibrer)
    float minLevelDb = -50.0f;          // niveau moyen minimal absolu de la fenêtre
    float marginDb = 8.0f;              // et au moins bruit de fond + marge
    std::size_t evaluateEvery = 5;      // trames entre deux évaluations (50 ms)
    float bandRatio = 0.25f;            // bande DTW = 25 % de la longueur du gabarit
    std::vector<float> scales{0.85f, 1.0f, 1.2f};
};

// Gabarit à partir d'un enregistrement brut 16 kHz (vide si que du silence).
dsp::FeatureMatrix makeTemplate(const std::vector<float>& samples, const dsp::Mfcc& mfcc);

// Charge modeles/*.wav (ordre alphabétique). Lève std::runtime_error si aucun.
std::vector<dsp::FeatureMatrix> loadTemplates(const std::string& directory, const dsp::Mfcc& mfcc);

// Lit modeles/seuil.txt ; renvoie `fallback` s'il est absent ou illisible.
float loadThreshold(const std::string& directory, float fallback);

// Distance minimale de chaque gabarit aux AUTRES (validation croisée « un
// contre tous ») : mesure à quel point les « Kenny » se ressemblent entre eux.
std::vector<float> leaveOneOutDistances(const std::vector<dsp::FeatureMatrix>& templates,
                                        float bandRatio);

class DtwWakeWordDetector final : public WakeWordDetector {
public:
    DtwWakeWordDetector(std::vector<dsp::FeatureMatrix> templates, WakeWordConfig config = {});

    bool feed(const float* samples, std::size_t count) override;
    void reset() override;

    // Meilleure distance de la dernière évaluation (+inf si fenêtre ignorée).
    float lastDistance() const { return lastDistance_; }
    // Plus petite distance vue depuis le dernier reset() (diagnostic, calibrage).
    float bestDistance() const { return bestDistance_; }
    std::size_t evaluations() const { return evaluations_; }

private:
    bool evaluate();

    dsp::Mfcc mfcc_;
    std::vector<dsp::FeatureMatrix> templates_;
    WakeWordConfig config_;
    std::size_t maxFrames_ = 0;
    std::vector<float> pending_;
    dsp::FeatureMatrix history_;
    std::vector<float> levels_;  // dBFS de chaque trame de history_
    dsp::NoiseFloor noise_;      // conservé par reset() : c'est la pièce, pas le mot
    std::vector<float> row_;
    std::size_t framesSinceEval_ = 0;
    std::size_t evaluations_ = 0;
    float lastDistance_;
    float bestDistance_;
};

}  // namespace av
