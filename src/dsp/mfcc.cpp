#include "dsp/mfcc.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace av::dsp {

namespace {

constexpr double kPi = 3.14159265358979323846;

double hzToMel(double hz) { return 2595.0 * std::log10(1.0 + hz / 700.0); }
double melToHz(double mel) { return 700.0 * (std::pow(10.0, mel / 2595.0) - 1.0); }

}  // namespace

void FeatureMatrix::dropFront(std::size_t count) {
    count = std::min(count, frames());
    data_.erase(data_.begin(), data_.begin() + static_cast<std::ptrdiff_t>(count * dims_));
}

FeatureMatrix FeatureMatrix::tail(std::size_t count) const {
    FeatureMatrix out(dims_);
    count = std::min(count, frames());
    out.data_.assign(data_.end() - static_cast<std::ptrdiff_t>(count * dims_), data_.end());
    return out;
}

void subtractMean(FeatureMatrix& features) {
    const std::size_t n = features.frames();
    const std::size_t d = features.dims();
    if (n == 0) return;
    std::vector<double> mean(d, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = 0; k < d; ++k) mean[k] += features.row(i)[k];
    }
    for (auto& m : mean) m /= static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = 0; k < d; ++k) features.row(i)[k] -= static_cast<float>(mean[k]);
    }
}

Mfcc::Mfcc(MfccConfig config)
    : config_(config),
      fft_(config.fftSize),
      window_(config.frameLength),
      dct_(config.coefficients * config.melBands),
      frame_(config.fftSize, 0.0f),
      spectrum_(config.fftSize / 2 + 1),
      melEnergies_(config.melBands) {
    if (config_.frameLength > config_.fftSize || config_.coefficients >= config_.melBands) {
        throw std::invalid_argument("Configuration MFCC incohérente.");
    }

    // Fenêtre de Hamming : adoucit les bords de la trame pour limiter les
    // fuites spectrales dues à la coupure brutale.
    const auto n = static_cast<double>(config_.frameLength - 1);
    for (std::size_t i = 0; i < config_.frameLength; ++i) {
        window_[i] = static_cast<float>(0.54 - 0.46 * std::cos(2.0 * kPi * static_cast<double>(i) / n));
    }

    // Banc de filtres Mel : melBands triangles régulièrement espacés en Mel,
    // donc serrés dans les graves et larges dans les aigus, comme l'oreille.
    const std::size_t bins = config_.fftSize / 2 + 1;
    const double lowMel = hzToMel(config_.lowHz);
    const double highMel = hzToMel(config_.highHz);
    std::vector<double> edges(config_.melBands + 2);  // en indices de bin (réels)
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const double mel = lowMel + (highMel - lowMel) * static_cast<double>(i) /
                                        static_cast<double>(config_.melBands + 1);
        edges[i] = melToHz(mel) * static_cast<double>(config_.fftSize) / config_.sampleRate;
    }
    for (std::size_t m = 0; m < config_.melBands; ++m) {
        const double left = edges[m], center = edges[m + 1], right = edges[m + 2];
        Filter filter;
        filter.firstBin = static_cast<std::size_t>(std::ceil(left));
        for (std::size_t b = filter.firstBin; b < bins && static_cast<double>(b) <= right; ++b) {
            const double x = static_cast<double>(b);
            const double w = x <= center ? (x - left) / (center - left) : (right - x) / (right - center);
            filter.weights.push_back(static_cast<float>(std::max(0.0, w)));
        }
        filters_.push_back(std::move(filter));
    }

    // DCT-II orthonormée : décorrèle les énergies log des filtres voisins.
    // On garde les lignes 1…coefficients (la ligne 0 serait c0).
    const auto bands = static_cast<double>(config_.melBands);
    for (std::size_t c = 0; c < config_.coefficients; ++c) {
        for (std::size_t m = 0; m < config_.melBands; ++m) {
            dct_[c * config_.melBands + m] = static_cast<float>(
                std::sqrt(2.0 / bands) *
                std::cos(kPi * static_cast<double>(c + 1) * (static_cast<double>(m) + 0.5) / bands));
        }
    }
}

float Mfcc::computeFrame(const float* frame, float* out, float* mel) const {
    double energy = 0.0;
    float previous = frame[0];
    for (std::size_t i = 0; i < config_.frameLength; ++i) {
        energy += static_cast<double>(frame[i]) * frame[i];
        const float emphasized = frame[i] - config_.preEmphasis * previous;
        previous = frame[i];
        frame_[i] = emphasized * window_[i];
    }
    // frame_[frameLength…fftSize) reste à zéro (complété une fois pour toutes).
    fft_.transform(frame_.data(), spectrum_.data());

    for (std::size_t m = 0; m < filters_.size(); ++m) {
        const Filter& f = filters_[m];
        float sum = 0.0f;
        for (std::size_t k = 0; k < f.weights.size(); ++k) sum += f.weights[k] * std::norm(spectrum_[f.firstBin + k]);
        melEnergies_[m] = std::log(std::max(sum, 1e-10f));  // plancher : pas de log(0)
    }
    if (mel) std::copy(melEnergies_.begin(), melEnergies_.end(), mel);
    for (std::size_t c = 0; c < config_.coefficients; ++c) {
        const float* basis = &dct_[c * config_.melBands];
        float acc = 0.0f;
        for (std::size_t m = 0; m < config_.melBands; ++m) acc += basis[m] * melEnergies_[m];
        out[c] = acc;
    }
    const double meanSquare = energy / static_cast<double>(config_.frameLength);
    return static_cast<float>(10.0 * std::log10(meanSquare + 1e-12));
}

FeatureMatrix Mfcc::compute(const float* samples, std::size_t count) const {
    FeatureMatrix out(config_.coefficients);
    std::vector<float> row(config_.coefficients);
    for (std::size_t start = 0; start + config_.frameLength <= count; start += config_.hop) {
        computeFrame(samples + start, row.data());
        out.append(row.data());
    }
    return out;
}

}  // namespace av::dsp
