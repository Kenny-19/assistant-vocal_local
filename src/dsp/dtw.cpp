#include "dsp/dtw.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace av::dsp {

namespace {

float frameDistance(const float* x, const float* y, std::size_t dims) {
    float sum = 0.0f;
    for (std::size_t k = 0; k < dims; ++k) {
        const float diff = x[k] - y[k];
        sum += diff * diff;
    }
    return std::sqrt(sum);
}

}  // namespace

float dtwDistance(const FeatureMatrix& a, const FeatureMatrix& b, std::size_t band) {
    constexpr float kInf = std::numeric_limits<float>::infinity();
    const std::size_t n = a.frames();
    const std::size_t m = b.frames();
    if (n == 0 || m == 0 || a.dims() != b.dims()) return kInf;

    // Fenêtre [lo, hi] de colonnes calculées pour la ligne i : autour de la
    // diagonale « étirée » j ≈ i·(m-1)/(n-1), à ±band.
    auto window = [&](std::size_t i, std::size_t& lo, std::size_t& hi) {
        if (band == 0) {
            lo = 0;
            hi = m - 1;
            return;
        }
        const std::size_t center = n == 1 ? 0 : i * (m - 1) / (n - 1);
        lo = center > band ? center - band : 0;
        hi = std::min(m - 1, center + band);
    };

    std::vector<float> prev(m, kInf), cur(m, kInf);
    std::size_t prevLo = 0, prevHi = 0, curLo = 0, curHi = 0;
    std::size_t staleLo = 1, staleHi = 0;  // fenêtre de l'ancienne ligne restée dans `cur` (vide au départ)

    for (std::size_t i = 0; i < n; ++i) {
        // `cur` contient la ligne i-2 : on n'efface que sa fenêtre, pas toute
        // la ligne, sinon on perdrait le bénéfice de la bande.
        for (std::size_t j = staleLo; j <= staleHi && j < m; ++j) cur[j] = kInf;
        window(i, curLo, curHi);
        for (std::size_t j = curLo; j <= curHi; ++j) {
            float best;
            if (i == 0 && j == 0) {
                best = 0.0f;
            } else {
                best = kInf;
                if (i > 0) best = std::min(best, prev[j]);
                if (j > 0) best = std::min(best, cur[j - 1]);
                if (i > 0 && j > 0) best = std::min(best, prev[j - 1]);
            }
            cur[j] = best == kInf ? kInf : best + frameDistance(a.row(i), b.row(j), a.dims());
        }
        std::swap(prev, cur);
        staleLo = prevLo;
        staleHi = prevHi;
        prevLo = curLo;
        prevHi = curHi;
    }
    const float total = prev[m - 1];
    return total == kInf ? kInf : total / static_cast<float>(n + m);
}

Alignment dtwAlign(const FeatureMatrix& a, const FeatureMatrix& b) {
    Alignment out;
    out.rows = a.frames();
    out.cols = b.frames();
    if (out.rows == 0 || out.cols == 0 || a.dims() != b.dims()) return out;
    const std::size_t n = out.rows, m = out.cols;
    out.local.resize(n * m);
    std::vector<float> acc(n * m);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < m; ++j) {
            const float d = frameDistance(a.row(i), b.row(j), a.dims());
            out.local[i * m + j] = d;
            float best = 0.0f;
            if (i > 0 || j > 0) {
                best = std::numeric_limits<float>::infinity();
                if (i > 0) best = std::min(best, acc[(i - 1) * m + j]);
                if (j > 0) best = std::min(best, acc[i * m + j - 1]);
                if (i > 0 && j > 0) best = std::min(best, acc[(i - 1) * m + j - 1]);
            }
            acc[i * m + j] = best + d;
        }
    }
    // Retour arrière : depuis (n-1, m-1), on remonte vers le prédécesseur le moins cher.
    std::size_t i = n - 1, j = m - 1;
    out.path.emplace_back(i, j);
    while (i > 0 || j > 0) {
        if (i == 0) --j;
        else if (j == 0) --i;
        else {
            const float diag = acc[(i - 1) * m + j - 1], up = acc[(i - 1) * m + j], left = acc[i * m + j - 1];
            if (diag <= up && diag <= left) { --i; --j; }
            else if (up <= left) --i;
            else --j;
        }
        out.path.emplace_back(i, j);
    }
    std::reverse(out.path.begin(), out.path.end());
    out.score = acc[n * m - 1] / static_cast<float>(n + m);
    return out;
}

}  // namespace av::dsp
