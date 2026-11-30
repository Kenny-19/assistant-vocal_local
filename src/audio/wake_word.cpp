#include "audio/wake_word.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

#include "audio/wav_file_source.hpp"
#include "dsp/dtw.hpp"
#include "dsp/vad.hpp"

namespace av {

namespace {
constexpr float kInf = std::numeric_limits<float>::infinity();

std::size_t bandFor(std::size_t frames, float ratio) {
    return std::max<std::size_t>(2, static_cast<std::size_t>(static_cast<float>(frames) * ratio));
}
}  // namespace

dsp::FeatureMatrix makeTemplate(const std::vector<float>& samples, const dsp::Mfcc& mfcc) {
    const std::vector<float> speech = dsp::trimSilence(samples, mfcc.config().sampleRate);
    dsp::FeatureMatrix features = mfcc.compute(speech.data(), speech.size());
    dsp::subtractMean(features);
    return features;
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

float loadThreshold(const std::string& directory, float fallback) {
    std::ifstream in(directory + "/seuil.txt");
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

DtwWakeWordDetector::DtwWakeWordDetector(std::vector<dsp::FeatureMatrix> templates,
                                         WakeWordConfig config)
    : templates_(std::move(templates)),
      config_(std::move(config)),
      history_(mfcc_.config().coefficients),
      row_(mfcc_.config().coefficients),
      lastDistance_(kInf),
      bestDistance_(kInf) {
    if (templates_.empty()) throw std::invalid_argument("Le détecteur a besoin d'au moins un modèle.");
    noise_.seed(-60.0f);
    const float maxScale = *std::max_element(config_.scales.begin(), config_.scales.end());
    for (const auto& t : templates_) {
        maxFrames_ = std::max(maxFrames_, static_cast<std::size_t>(std::ceil(static_cast<float>(t.frames()) * maxScale)));
    }
}

void DtwWakeWordDetector::reset() {
    pending_.clear();
    history_ = dsp::FeatureMatrix(mfcc_.config().coefficients);
    levels_.clear();
    framesSinceEval_ = 0;
    lastDistance_ = bestDistance_ = kInf;
}

bool DtwWakeWordDetector::feed(const float* samples, std::size_t count) {
    const auto& cfg = mfcc_.config();
    pending_.insert(pending_.end(), samples, samples + count);
    std::size_t offset = 0;
    bool detected = false;
    while (offset + cfg.frameLength <= pending_.size()) {
        const float level = mfcc_.computeFrame(&pending_[offset], row_.data());
        if (level < noise_.value() + config_.marginDb) noise_.update(level);
        levels_.push_back(level);
        history_.append(row_.data());
        offset += cfg.hop;
        if (history_.frames() > maxFrames_) {
            history_.dropFront(1);
            levels_.erase(levels_.begin());
        }
        if (++framesSinceEval_ >= config_.evaluateEvery) {
            framesSinceEval_ = 0;
            if (evaluate()) {
                detected = true;
                break;
            }
        }
    }
    if (detected) {
        // Période réfractaire : on oublie le passé pour ne pas redéclencher
        // sur le même « Kenny ».
        const float best = bestDistance_;
        const float last = lastDistance_;
        reset();
        bestDistance_ = best;
        lastDistance_ = last;
        return true;
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(offset));
    return false;
}

bool DtwWakeWordDetector::evaluate() {
    ++evaluations_;
    lastDistance_ = kInf;
    const std::size_t available = history_.frames();
    const float minLevel = std::max(config_.minLevelDb, noise_.value() + config_.marginDb);
    for (const auto& tpl : templates_) {
        const std::size_t band = bandFor(tpl.frames(), config_.bandRatio);
        for (float scale : config_.scales) {
            const auto width = static_cast<std::size_t>(std::lround(static_cast<float>(tpl.frames()) * scale));
            if (width == 0 || width > available) continue;

            float level = 0.0f;
            for (std::size_t k = levels_.size() - width; k < levels_.size(); ++k) level += levels_[k];
            if (level / static_cast<float>(width) < minLevel) continue;

            dsp::FeatureMatrix candidate = history_.tail(width);
            dsp::subtractMean(candidate);
            lastDistance_ = std::min(lastDistance_, dsp::dtwDistance(tpl, candidate, band));
        }
    }
    bestDistance_ = std::min(bestDistance_, lastDistance_);
    return lastDistance_ < config_.threshold;
}

}  // namespace av
