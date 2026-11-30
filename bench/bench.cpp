// Benchmarks du module de calcul (make bench).
//
// Méthode : chaque mesure est répétée, on garde la MÉDIANE (robuste aux
// interruptions du système) ; le résultat de chaque calcul est accumulé dans
// une variable `volatile` pour que le compilateur ne supprime pas le travail.
// Compilé en -O2 comme l'exécutable.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

#include "audio/wake_word.hpp"
#include "dsp/dtw.hpp"
#include "dsp/fft.hpp"
#include "dsp/mfcc.hpp"

namespace {

volatile float gSink = 0.0f;

// Durée médiane (en ns) d'un appel de `work`, sur `runs` séries de `inner` appels.
double medianNs(const std::function<void()>& work, int runs, int inner) {
    std::vector<double> samples;
    for (int r = 0; r < runs; ++r) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < inner; ++i) work();
        const auto stop = std::chrono::steady_clock::now();
        samples.push_back(std::chrono::duration<double, std::nano>(stop - start).count() / inner);
    }
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

std::vector<float> speechLike(double seconds, unsigned seed) {
    // Alternance de « syllabes » (balayages) et de silences bruités.
    std::mt19937 rng(seed);
    std::normal_distribution<float> noise(0.0f, 0.002f);
    std::uniform_real_distribution<double> freq(200.0, 2500.0);
    std::vector<float> out(static_cast<std::size_t>(seconds * 16000));
    double f = freq(rng), phase = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (i % 4000 == 0) f = freq(rng);
        const bool voiced = (i / 8000) % 2 == 0;
        phase += 2.0 * 3.14159265358979 * f / 16000.0;
        out[i] = noise(rng) + (voiced ? 0.3f * static_cast<float>(std::sin(phase)) : 0.0f);
    }
    return out;
}

av::dsp::FeatureMatrix randomFeatures(std::size_t frames, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist;
    av::dsp::FeatureMatrix m(12);
    std::vector<float> row(12);
    for (std::size_t i = 0; i < frames; ++i) {
        for (auto& v : row) v = dist(rng);
        m.append(row.data());
    }
    return m;
}

}  // namespace

int main() {
    std::printf("Benchmarks — médiane de plusieurs séries, -O2\n\n");

    // 1. FFT contre DFT naïve, N = 512 (taille utilisée par les MFCC).
    {
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> d(-1.0f, 1.0f);
        std::vector<std::complex<float>> input(512);
        for (auto& x : input) x = {d(rng), 0.0f};
        const av::dsp::Fft fft(512);
        auto data = input;
        const double fftNs = medianNs([&] { data = input; fft.transform(data); gSink = gSink + data[3].real(); }, 15, 2000);
        const double dftNs = medianNs([&] { gSink = gSink + av::dsp::naiveDft(input)[3].real(); }, 5, 3);
        std::printf("FFT 512 points        : %9.1f µs   (DFT naïve : %9.1f µs, ×%.0f plus rapide)\n",
                    fftNs / 1000, dftNs / 1000, dftNs / fftNs);
    }

    // 2. MFCC : coût d'une trame ; une trame arrive toutes les 10 ms.
    {
        const av::dsp::Mfcc mfcc;
        const auto signal = speechLike(1.0, 2);
        std::vector<float> out(12);
        std::size_t pos = 0;
        const double ns = medianNs([&] {
            gSink = gSink + mfcc.computeFrame(&signal[pos], out.data());
            pos = (pos + 160) % (signal.size() - 400);
        }, 15, 2000);
        std::printf("MFCC d'une trame      : %9.1f µs   (budget temps réel : 10 000 µs → %.2f %% d'un cœur)\n",
                    ns / 1000, ns / 1000 / 10000 * 100);
    }

    // 3. DTW : gabarit de 60 trames (0,6 s) contre fenêtre de 70 trames.
    {
        const auto a = randomFeatures(60, 3);
        const auto b = randomFeatures(70, 4);
        const double full = medianNs([&] { gSink = gSink + av::dsp::dtwDistance(a, b, 0); }, 15, 500);
        const double band = medianNs([&] { gSink = gSink + av::dsp::dtwDistance(a, b, 15); }, 15, 500);
        std::printf("DTW 60×70, complète   : %9.1f µs\n", full / 1000);
        std::printf("DTW 60×70, bande ±15  : %9.1f µs   (×%.1f plus rapide)\n", band / 1000, full / band);
    }

    // 4. Détecteur complet : 6 gabarits, 3 échelles, évaluation toutes les 50 ms.
    {
        const av::dsp::Mfcc mfcc;
        std::vector<av::dsp::FeatureMatrix> templates;
        for (unsigned s = 0; s < 6; ++s) templates.push_back(randomFeatures(55 + 3 * s, 10 + s));
        av::WakeWordConfig config;
        config.threshold = 0.0f;  // ne déclenche jamais : on mesure le pire cas
        const auto audio = speechLike(10.0, 5);
        const double ns = medianNs([&] {
            av::DtwWakeWordDetector detector(templates, config);
            for (std::size_t i = 0; i < audio.size(); i += 160) detector.feed(&audio[i], 160);
            gSink = gSink + detector.bestDistance();
        }, 7, 1);
        std::printf("Détecteur, 10 s audio : %9.1f ms   (%.2f %% d'un cœur ; facteur temps réel ×%.0f)\n",
                    ns / 1e6, ns / 1e6 / 10000 * 100, 10000 / (ns / 1e6));
    }
    return 0;
}
