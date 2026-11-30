#include "dsp/fft.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace av::dsp {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

Fft::Fft(std::size_t size) : size_(size), bitReversed_(size), twiddles_(size / 2) {
    if (size < 2 || (size & (size - 1)) != 0) {
        throw std::invalid_argument("La taille de la FFT doit être une puissance de 2.");
    }
    std::size_t bits = 0;
    while ((std::size_t{1} << bits) < size) ++bits;

    // Indice i écrit à l'envers sur `bits` bits : ordre d'entrée de Cooley-Tukey.
    for (std::size_t i = 0; i < size; ++i) {
        std::size_t r = 0;
        for (std::size_t b = 0; b < bits; ++b) r |= ((i >> b) & 1u) << (bits - 1 - b);
        bitReversed_[i] = r;
    }
    // Calcul en double puis conversion : moins d'erreur d'arrondi cumulée.
    for (std::size_t k = 0; k < size / 2; ++k) {
        const double angle = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(size);
        twiddles_[k] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
    }
}

void Fft::transform(std::vector<std::complex<float>>& data) const {
    if (data.size() != size_) throw std::invalid_argument("Taille de données ≠ taille de la FFT.");

    for (std::size_t i = 0; i < size_; ++i) {
        if (i < bitReversed_[i]) std::swap(data[i], data[bitReversed_[i]]);
    }
    // Étages de « papillons » : blocs de taille 2, 4, 8… jusqu'à N.
    for (std::size_t length = 2; length <= size_; length <<= 1) {
        const std::size_t half = length / 2;
        const std::size_t stride = size_ / length;  // pas dans la table des twiddles
        for (std::size_t start = 0; start < size_; start += length) {
            for (std::size_t k = 0; k < half; ++k) {
                const std::complex<float> t = twiddles_[k * stride] * data[start + k + half];
                const std::complex<float> u = data[start + k];
                data[start + k] = u + t;
                data[start + k + half] = u - t;
            }
        }
    }
}

RealFft::RealFft(std::size_t size)
    : size_(size), half_(size >= 4 ? size / 2 : 2), twiddles_(size / 2 + 1), packed_(size / 2) {
    if (size < 4 || (size & (size - 1)) != 0) {
        throw std::invalid_argument("La taille de la FFT réelle doit être une puissance de 2 ≥ 4.");
    }
    for (std::size_t k = 0; k <= size / 2; ++k) {
        const double angle = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(size);
        twiddles_[k] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
    }
}

void RealFft::transform(const float* input, std::complex<float>* out) const {
    const std::size_t half = size_ / 2;
    for (std::size_t m = 0; m < half; ++m) packed_[m] = {input[2 * m], input[2 * m + 1]};
    half_.transform(packed_);
    // Z = FFT(pairs + i·impairs). Pour chaque k : E = spectre des pairs,
    // O = spectre des impairs, puis X[k] = E[k] + W^k · O[k] (papillon final).
    for (std::size_t k = 0; k <= half; ++k) {
        const std::complex<float> zk = packed_[k % half];
        const std::complex<float> zc = std::conj(packed_[(half - k) % half]);
        const std::complex<float> even = 0.5f * (zk + zc);
        const std::complex<float> odd = std::complex<float>(0.0f, -0.5f) * (zk - zc);
        out[k] = even + twiddles_[k] * odd;
    }
}

std::vector<std::complex<float>> naiveDft(const std::vector<std::complex<float>>& input) {
    const std::size_t n = input.size();
    std::vector<std::complex<float>> out(n);
    for (std::size_t k = 0; k < n; ++k) {
        std::complex<double> sum = 0.0;
        for (std::size_t t = 0; t < n; ++t) {
            const double angle = -2.0 * kPi * static_cast<double>(k * t % n) / static_cast<double>(n);
            sum += std::complex<double>(input[t]) * std::polar(1.0, angle);
        }
        out[k] = std::complex<float>(sum);
    }
    return out;
}

}  // namespace av::dsp
