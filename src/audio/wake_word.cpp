#include "audio/wake_word.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

#include "audio/wav_file_source.hpp"

namespace av {

namespace {

constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr std::size_t kMelHistory = 300;  // 3 s de spectrogramme à l'écran

std::size_t bandFor(std::size_t frames, float ratio) {
    return std::max<std::size_t>(2, static_cast<std::size_t>(static_cast<float>(frames) * ratio));
}

std::size_t longest(const std::vector<dsp::FeatureMatrix>& templates) {
    std::size_t n = 0;
    for (const auto& t : templates) n = std::max(n, t.frames());
    return n;
}

}  // namespace

// --- Fonctions communes --------------------------------------------------

const char* algorithmName(WakeAlgorithm algorithm) {
    return algorithm == WakeAlgorithm::Streaming ? "flux" : "fenetres";
}

std::optional<WakeAlgorithm> parseAlgorithm(const std::string& name) {
    if (name == "flux") return WakeAlgorithm::Streaming;
    if (name == "fenetres") return WakeAlgorithm::Sliding;
    return std::nullopt;
}

std::string thresholdFile(const std::string& directory, WakeAlgorithm algorithm) {
    return directory + (algorithm == WakeAlgorithm::Streaming ? "/seuil.txt" : "/seuil-fenetres.txt");
}

dsp::FeatureMatrix makeTemplate(const std::vector<float>& samples, const dsp::Mfcc& mfcc) {
    const std::vector<float> speech = dsp::trimSilence(samples, mfcc.config().sampleRate);
    return mfcc.compute(speech.data(), speech.size());
}

std::vector<dsp::FeatureMatrix> loadTemplates(const std::string& directory, const dsp::Mfcc& mfcc) {
    namespace fs = std::filesystem;
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
        throw std::runtime_error("Dossier de modèles introuvable : " + directory);
    }
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().extension() == ".wav") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    std::vector<dsp::FeatureMatrix> templates;
    for (const auto& file : files) {
        auto features = makeTemplate(readWav(file.string()), mfcc);
        if (features.frames() < 10) {  // < 100 ms de parole : enregistrement raté
            throw std::runtime_error("Modèle trop court ou silencieux : " + file.string());
        }
        templates.push_back(std::move(features));
    }
    if (templates.empty()) throw std::runtime_error("Aucun modèle .wav dans " + directory);
    return templates;
}

float loadThreshold(const std::string& directory, WakeAlgorithm algorithm, float fallback) {
    std::ifstream in(thresholdFile(directory, algorithm));
    float value = 0.0f;
    if (in >> value && value > 0.0f && std::isfinite(value)) return value;
    return fallback;
}

std::vector<float> leaveOneOutDistances(const std::vector<dsp::FeatureMatrix>& templates,
                                        float bandRatio) {
    std::vector<float> out;
    for (std::size_t i = 0; i < templates.size(); ++i) {
        float best = kInf;
        for (std::size_t j = 0; j < templates.size(); ++j) {
            if (i == j) continue;
            const std::size_t band = bandFor(templates[j].frames(), bandRatio);
            best = std::min(best, dsp::dtwDistance(templates[j], templates[i], band));
        }
        out.push_back(best);
    }
    return out;
}

std::unique_ptr<ScoringWakeDetector> makeDetector(std::vector<dsp::FeatureMatrix> templates,
                                                  const WakeWordConfig& config) {
    if (config.algorithm == WakeAlgorithm::Streaming) {
        return std::make_unique<StreamingWakeDetector>(std::move(templates), config);
    }
    return std::make_unique<SlidingWakeDetector>(std::move(templates), config);
}

// --- Base commune --------------------------------------------------------

ScoringWakeDetector::ScoringWakeDetector(WakeWordConfig config, std::size_t templateCount)
    : config_(std::move(config)),
      lastDistance_(kInf),
      bestDistance_(kInf),
      row_(mfcc_.config().coefficients),
      melRow_(mfcc_.config().melBands),
      mel_(kMelHistory, mfcc_.config().melBands),
      templateCount_(templateCount) {
    if (templateCount == 0) throw std::invalid_argument("Le détecteur a besoin d'au moins un modèle.");
    noise_.seed(-60.0f);
}

template <class OnFrame>
bool ScoringWakeDetector::forEachFrame(const float* samples, std::size_t count, OnFrame onFrame) {
    const auto& cfg = mfcc_.config();
    pending_.insert(pending_.end(), samples, samples + count);
    std::size_t offset = 0;
    while (offset + cfg.frameLength <= pending_.size()) {
        const float level = mfcc_.computeFrame(&pending_[offset], row_.data(), melRow_.data());
        std::copy(melRow_.begin(), melRow_.end(), mel_.push());
        // Le bruit de fond n'apprend que sur les trames qui ne sont pas de la parole.
        if (level < noise_.value() + config_.marginDb) noise_.update(level);
        offset += cfg.hop;
        if (onFrame(row_.data(), level)) {
            pending_.clear();  // période réfractaire : le reste du bloc est oublié
            return true;
        }
    }
    // Reste < 1 trame : coût O(taille du bloc), une fois par bloc (pas par trame).
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(offset));
    return false;
}

// --- v2 : DTW en flux ----------------------------------------------------

StreamingWakeDetector::StreamingWakeDetector(std::vector<dsp::FeatureMatrix> templates,
                                             WakeWordConfig config)
    : ScoringWakeDetector(std::move(config), templates.size()),
      features_(static_cast<std::size_t>(std::ceil(static_cast<float>(longest(templates)) *
                                                    config_.maxStretch)) + 2,
                mfcc_.config().coefficients),
      levelSums_(features_.capacity() + 1, 0.0) {
    for (auto& t : templates) matchers_.emplace_back(std::move(t));
}

void StreamingWakeDetector::reset() {
    for (auto& m : matchers_) m.reset();
    features_.clear();
    frame_ = 0;
    pendingHit_.reset();
    sincePending_ = 0;
    forgetPending();
    lastDistance_ = bestDistance_ = kInf;
}

bool StreamingWakeDetector::feed(const float* samples, std::size_t count) {
    return forEachFrame(samples, count, [this](const float* f, float level) { return onFrame(f, level); });
}

bool StreamingWakeDetector::onFrame(const float* features, float level) {
    const std::size_t t = frame_++;
    std::copy(features, features + features_.dims(), features_.push());
    // Sommes cumulées circulaires : moyenne du niveau sur [s, t] en O(1).
    const std::size_t cap = levelSums_.size();
    levelSums_[t % cap] = (t == 0 ? 0.0 : levelSums_[(t - 1) % cap]) + level;

    std::optional<Candidate> best;
    for (std::size_t k = 0; k < matchers_.size(); ++k) {
        const float score = matchers_[k].push(features);  // O(T) : une colonne
        if (!std::isfinite(score) || (best && score >= best->score)) continue;
        const std::size_t start = matchers_[k].matchStart();
        const std::size_t length = t - start + 1;
        const auto rows = static_cast<float>(matchers_[k].rows());
        if (static_cast<float>(length) < config_.minStretch * rows ||
            static_cast<float>(length) > config_.maxStretch * rows || length >= cap) {
            continue;  // segment trop court ou trop long pour être ce mot
        }
        const double before = start == 0 ? 0.0 : levelSums_[(start - 1) % cap];
        if (!loudEnough(static_cast<float>((levelSums_[t % cap] - before) / static_cast<double>(length)))) {
            continue;  // segment sous le bruit de fond : on ne juge pas le silence
        }
        best = Candidate{score, k, start, t};
    }
    lastDistance_ = best ? best->score : kInf;
    bestDistance_ = std::min(bestDistance_, lastDistance_);

    // Décision : on attend que le score remonte (ou confirmFrames trames)
    // pour retenir le CREUX, c'est-à-dire la fin la plus juste du mot.
    const bool below = best && best->score < config_.threshold;
    if (below && (!pendingHit_ || best->score < pendingHit_->score)) {
        pendingHit_ = best;
        sincePending_ = 0;
        return false;
    }
    if (pendingHit_ && (!below || ++sincePending_ >= config_.confirmFrames)) {
        fire(*pendingHit_);
        return true;
    }
    return false;
}

void StreamingWakeDetector::fire(const Candidate& c) {
    // Le segment reconnu est encore dans le tampon : on le recopie et on
    // calcule l'alignement complet, une seule fois, pour l'afficher.
    dsp::FeatureMatrix segment(features_.dims());
    const std::size_t newest = frame_ - 1;
    for (std::size_t a = c.start; a <= c.end; ++a) {
        const std::size_t age = newest - a;
        if (age < features_.size()) segment.append(features_.row(features_.size() - 1 - age));
    }
    Detection d;
    d.score = c.score;
    d.templateIndex = c.templateIndex;
    d.frames = c.end - c.start + 1;
    d.alignment = dsp::dtwAlign(matchers_[c.templateIndex].pattern(), segment);
    detection_ = std::move(d);

    // Période réfractaire : on repart de zéro pour ne pas redéclencher sur le
    // même « Kenny » (on garde les scores pour le diagnostic).
    const float last = c.score, best = bestDistance_;
    reset();
    lastDistance_ = last;
    bestDistance_ = best;
}

// --- v1 : fenêtres glissantes (référence) --------------------------------

SlidingWakeDetector::SlidingWakeDetector(std::vector<dsp::FeatureMatrix> templates, WakeWordConfig config)
    : ScoringWakeDetector(std::move(config), templates.size()),
      templates_(std::move(templates)),
      maxFrames_(static_cast<std::size_t>(std::ceil(
          static_cast<float>(longest(templates_)) *
          *std::max_element(config_.scales.begin(), config_.scales.end())))),
      history_(maxFrames_, mfcc_.config().coefficients),
      levels_(maxFrames_) {
    for (auto& t : templates_) dsp::subtractMean(t);  // la v1 compare des segments normalisés
}

void SlidingWakeDetector::reset() {
    history_.clear();
    levels_.clear();
    framesSinceEval_ = 0;
    forgetPending();
    lastDistance_ = bestDistance_ = kInf;
}

bool SlidingWakeDetector::feed(const float* samples, std::size_t count) {
    return forEachFrame(samples, count, [this](const float* f, float level) {
        std::copy(f, f + history_.dims(), history_.push());
        levels_.push(level);
        if (++framesSinceEval_ < config_.evaluateEvery) return false;
        framesSinceEval_ = 0;
        if (!evaluate()) return false;
        const float last = lastDistance_, best = bestDistance_;
        reset();
        lastDistance_ = last;
        bestDistance_ = best;
        return true;
    });
}

bool SlidingWakeDetector::evaluate() {
    lastDistance_ = kInf;
    const std::size_t available = history_.size();
    for (std::size_t k = 0; k < templates_.size(); ++k) {
        const auto& tpl = templates_[k];
        const std::size_t band = bandFor(tpl.frames(), config_.bandRatio);
        for (float scale : config_.scales) {
            const auto width = static_cast<std::size_t>(std::lround(static_cast<float>(tpl.frames()) * scale));
            if (width == 0 || width > available) continue;

            float level = 0.0f;
            for (std::size_t i = available - width; i < available; ++i) level += levels_[i];
            if (!loudEnough(level / static_cast<float>(width))) continue;

            // Le coût de la v1 : copier puis normaliser chaque fenêtre candidate.
            dsp::FeatureMatrix candidate(history_.dims());
            for (std::size_t i = available - width; i < available; ++i) candidate.append(history_.row(i));
            dsp::subtractMean(candidate);
            const float d = dsp::dtwDistance(tpl, candidate, band);
            if (d < lastDistance_) {
                lastDistance_ = d;
                if (d < config_.threshold) {
                    Detection det;
                    det.score = d;
                    det.templateIndex = k;
                    det.frames = width;
                    det.alignment = dsp::dtwAlign(tpl, candidate);
                    detection_ = std::move(det);
                }
            }
        }
    }
    bestDistance_ = std::min(bestDistance_, lastDistance_);
    return lastDistance_ < config_.threshold;
}

}  // namespace av
