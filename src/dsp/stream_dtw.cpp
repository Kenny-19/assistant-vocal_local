#include "dsp/stream_dtw.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace av::dsp {

namespace {

constexpr float kInf = std::numeric_limits<float>::infinity();

float distance(const float* x, const float* y, std::size_t dims) {
    float sum = 0.0f;
    for (std::size_t k = 0; k < dims; ++k) {
        const float diff = x[k] - y[k];
        sum += diff * diff;
    }
    return std::sqrt(sum);
}

}  // namespace

StreamingDtw::StreamingDtw(FeatureMatrix pattern) : pattern_(std::move(pattern)) {
    if (pattern_.frames() == 0) throw std::invalid_argument("Gabarit vide.");
    const std::size_t n = pattern_.frames();
    cost_.assign(n, kInf);
    prevCost_.assign(n, kInf);
    weight_.assign(n, 1.0f);
    prevWeight_.assign(n, 1.0f);
    start_.assign(n, 0);
    prevStart_.assign(n, 0);
}

void StreamingDtw::reset() {
    std::fill(prevCost_.begin(), prevCost_.end(), kInf);
    std::fill(cost_.begin(), cost_.end(), kInf);
    t_ = 0;
}

float StreamingDtw::push(const float* frame) {
    const std::size_t n = pattern_.frames();
    const std::size_t dims = pattern_.dims();
    std::swap(cost_, prevCost_);  // l'ancienne colonne devient « t-1 »
    std::swap(weight_, prevWeight_);
    std::swap(start_, prevStart_);

    for (std::size_t i = 0; i < n; ++i) {
        const float d = distance(pattern_.row(i), frame, dims);
        // Chaque prédécesseur propose (coût, poids, début) ; on garde celui de
        // plus faible coût MOYEN, pour ne pas favoriser les chemins courts.
        float bestCost = kInf, bestWeight = 1.0f;
        std::size_t bestStart = t_;
        auto consider = [&](float c, float w, std::size_t s) {
            if (c == kInf) return;
            if (bestCost == kInf || c * bestWeight < bestCost * w) {  // c/w < best/bw, sans division
                bestCost = c;
                bestWeight = w;
                bestStart = s;
            }
        };
        if (i == 0) {
            consider(d, 1.0f, t_);  // début libre : un nouvel alignement commence ici
            consider(prevCost_[0] + d, prevWeight_[0] + 1.0f, prevStart_[0]);  // Q[0] s'étire
        } else {
            consider(prevCost_[i - 1] + 2.0f * d, prevWeight_[i - 1] + 2.0f, prevStart_[i - 1]);  // diagonale
            consider(prevCost_[i] + d, prevWeight_[i] + 1.0f, prevStart_[i]);                     // le flux avance
            consider(cost_[i - 1] + d, weight_[i - 1] + 1.0f, start_[i - 1]);                     // le gabarit avance
        }
        cost_[i] = bestCost;
        weight_[i] = bestWeight;
        start_[i] = bestStart;
    }
    ++t_;
    const float last = cost_[n - 1];
    return last == kInf ? kInf : last / weight_[n - 1];
}

}  // namespace av::dsp
