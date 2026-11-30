#pragma once
// MFCC (Mel-Frequency Cepstral Coefficients) : résumer 25 ms de son en
// 12 nombres qui décrivent la forme du spectre, comme l'oreille la perçoit.
//
// Chaîne pour une trame de 400 échantillons (25 ms à 16 kHz), toutes les
// 10 ms (pas de 160) :
//   pré-accentuation → fenêtre de Hamming → FFT réelle 512 → puissance
//   → 26 filtres triangulaires sur l'échelle Mel → log → DCT-II
//   → coefficients 1 à 12 (c0, qui ne mesure que le volume, est écarté).
//
// Tout ce qui ne dépend pas du signal (fenêtre, filtres, matrice DCT,
// tables FFT) est précalculé dans le constructeur.

#include <complex>
#include <cstddef>
#include <vector>

#include "dsp/fft.hpp"

namespace av::dsp {

struct MfccConfig {
    int sampleRate = 16000;
    std::size_t frameLength = 400;  // 25 ms
    std::size_t hop = 160;          // 10 ms
    std::size_t fftSize = 512;      // puissance de 2 ≥ frameLength
    std::size_t melBands = 26;
    std::size_t coefficients = 12;  // c1…c12
    float preEmphasis = 0.97f;      // relève les aigus, atténués dans la voix
    float lowHz = 20.0f;
    float highHz = 8000.0f;         // fréquence de Nyquist à 16 kHz
};

// Matrice trames × dimensions, stockée à plat (une seule allocation,
// lignes contiguës en mémoire : meilleur pour le cache que vector<vector>).
class FeatureMatrix {
public:
    explicit FeatureMatrix(std::size_t dims = 0) : dims_(dims) {}
    std::size_t dims() const { return dims_; }
    std::size_t frames() const { return dims_ ? data_.size() / dims_ : 0; }
    const float* row(std::size_t i) const { return data_.data() + i * dims_; }
    float* row(std::size_t i) { return data_.data() + i * dims_; }
    void append(const float* values) { data_.insert(data_.end(), values, values + dims_); }
    void dropFront(std::size_t count);
    // Copie des `count` dernières trames.
    FeatureMatrix tail(std::size_t count) const;

private:
    std::size_t dims_;
    std::vector<float> data_;
};

// Normalisation cepstrale par la moyenne (CMN) : retire à chaque dimension
// sa moyenne sur l'énoncé. Compense en grande partie le micro et la pièce.
void subtractMean(FeatureMatrix& features);

class Mfcc {
public:
    explicit Mfcc(MfccConfig config = {});
    const MfccConfig& config() const { return config_; }

    // Une trame de frameLength échantillons → `coefficients` valeurs dans `out`.
    // Si `mel` n'est pas nul, y copie aussi les melBands énergies log (pour
    // afficher le spectrogramme). Renvoie le niveau de la trame en dBFS.
    // Utilise des tampons internes : pas d'allocation, mais pas thread-safe.
    float computeFrame(const float* frame, float* out, float* mel = nullptr) const;

    // Toutes les trames complètes d'un signal (sans CMN).
    FeatureMatrix compute(const float* samples, std::size_t count) const;

private:
    struct Filter {
        std::size_t firstBin;
        std::vector<float> weights;
    };

    MfccConfig config_;
    RealFft fft_;
    std::vector<float> window_;
    std::vector<Filter> filters_;
    std::vector<float> dct_;  // coefficients × melBands
    mutable std::vector<float> frame_;                  // trame fenêtrée + zéros
    mutable std::vector<std::complex<float>> spectrum_;  // fftSize/2 + 1 fréquences
    mutable std::vector<float> melEnergies_;
};

}  // namespace av::dsp
