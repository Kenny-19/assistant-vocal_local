#pragma once
// Transformée de Fourier rapide (FFT), radix 2, itérative, en place.
//
// Pourquoi l'écrire soi-même ? C'est le calcul le plus coûteux des MFCC, et
// le cœur du thème « calcul & performance » : on passe d'une DFT naïve en
// O(N²) à O(N log N). Pour N = 512 : 262 144 contre 4 608 multiplications
// complexes. Le benchmark (make bench) mesure l'écart réel.
//
// Optimisations : la table de permutation « bit-reversal » et les facteurs
// de rotation (twiddles) sont précalculés une fois dans le constructeur ;
// la transformée elle-même n'alloue rien.

#include <complex>
#include <cstddef>
#include <vector>

namespace av::dsp {

class Fft {
public:
    // `size` doit être une puissance de 2 (sinon std::invalid_argument).
    explicit Fft(std::size_t size);

    std::size_t size() const { return size_; }

    // Transformée directe en place ; data.size() doit valoir size().
    void transform(std::vector<std::complex<float>>& data) const;

private:
    std::size_t size_;
    std::vector<std::size_t> bitReversed_;
    std::vector<std::complex<float>> twiddles_;  // e^{-2iπk/N}, k < N/2
};

// Référence O(N²), utilisée par les tests (exactitude) et le benchmark.
std::vector<std::complex<float>> naiveDft(const std::vector<std::complex<float>>& input);

}  // namespace av::dsp
