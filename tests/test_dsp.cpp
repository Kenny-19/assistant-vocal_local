#include <cmath>
#include <cstdlib>
#include <random>
#include <stdexcept>
#include <unistd.h>

#include "audio/wake_word.hpp"
#include "audio/wav_file_source.hpp"
#include "dsp/dtw.hpp"
#include "dsp/fft.hpp"
#include "dsp/mfcc.hpp"
#include "dsp/vad.hpp"
#include "test.hpp"

using av::dsp::FeatureMatrix;

namespace {

constexpr double kPi = 3.14159265358979323846;

// Balayage de fréquence (« chirp ») : un signal qui change dans le temps,
// comme un mot. Montant ou descendant selon f0 < f1 ou f0 > f1.
std::vector<float> chirp(double seconds, double f0, double f1, float amplitude = 0.3f) {
    const auto n = static_cast<std::size_t>(seconds * 16000);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / 16000.0;
        const double phase = 2.0 * kPi * (f0 * t + (f1 - f0) * t * t / (2.0 * seconds));
        out[i] = amplitude * static_cast<float>(std::sin(phase));
    }
    return out;
}

std::vector<float> noise(double seconds, float amplitude, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, amplitude);
    std::vector<float> out(static_cast<std::size_t>(seconds * 16000));
    for (auto& s : out) s = dist(rng);
    return out;
}

std::vector<float> concat(std::initializer_list<std::vector<float>> parts) {
    std::vector<float> out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

FeatureMatrix sequence(std::initializer_list<float> values) {
    FeatureMatrix m(1);
    for (float v : values) m.append(&v);
    return m;
}

}  // namespace

TEST(fft_egale_la_dft_naive) {
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<std::complex<float>> data(64);
    for (auto& x : data) x = {dist(rng), dist(rng)};
    const auto expected = av::dsp::naiveDft(data);
    av::dsp::Fft(64).transform(data);
    float maxError = 0.0f;
    for (std::size_t k = 0; k < data.size(); ++k) maxError = std::max(maxError, std::abs(data[k] - expected[k]));
    CHECK(maxError < 1e-4f);
}

TEST(fft_sinusoide_pic_au_bon_indice) {
    std::vector<std::complex<float>> data(256);
    for (std::size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<float>(std::cos(2.0 * kPi * 10.0 * static_cast<double>(i) / 256.0));
    }
    av::dsp::Fft(256).transform(data);
    std::size_t peak = 0;
    for (std::size_t k = 0; k < 128; ++k) {
        if (std::abs(data[k]) > std::abs(data[peak])) peak = k;
    }
    CHECK_EQ(peak, std::size_t{10});
    CHECK(std::abs(std::abs(data[10]) - 128.0f) < 1e-2f);  // N/2 pour un cosinus d'amplitude 1
}

TEST(fft_refuse_taille_non_puissance_de_2) {
    bool thrown = false;
    try { av::dsp::Fft fft(100); } catch (const std::invalid_argument&) { thrown = true; }
    CHECK(thrown);
}

TEST(dtw_identique_nul_et_etirement_tolere) {
    const auto a = sequence({0, 1, 2, 3, 2, 1, 0});
    const auto stretched = sequence({0, 0, 1, 1, 2, 2, 3, 3, 2, 2, 1, 1, 0, 0});
    const auto different = sequence({3, 2, 1, 0, 1, 2, 3});
    CHECK_EQ(av::dsp::dtwDistance(a, a), 0.0f);
    CHECK_EQ(av::dsp::dtwDistance(a, stretched), 0.0f);  // même forme, vitesse ×2
    CHECK(av::dsp::dtwDistance(a, different) > 0.5f);
}

TEST(dtw_bande_large_egale_matrice_complete) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    FeatureMatrix a(3), b(3);
    for (int i = 0; i < 40; ++i) { float r[3] = {dist(rng), dist(rng), dist(rng)}; a.append(r); }
    for (int i = 0; i < 52; ++i) { float r[3] = {dist(rng), dist(rng), dist(rng)}; b.append(r); }
    const float full = av::dsp::dtwDistance(a, b, 0);
    CHECK_EQ(av::dsp::dtwDistance(a, b, 100), full);
    CHECK(av::dsp::dtwDistance(a, b, 3) >= full);  // la bande restreint : jamais mieux
    CHECK(std::isinf(av::dsp::dtwDistance(a, FeatureMatrix(3))));
}

TEST(mfcc_nombre_de_trames_et_cmn) {
    const av::dsp::Mfcc mfcc;
    const auto signal = chirp(1.0, 200, 3000);
    auto features = mfcc.compute(signal.data(), signal.size());
    CHECK_EQ(features.frames(), std::size_t{1 + (16000 - 400) / 160});
    CHECK_EQ(features.dims(), std::size_t{12});
    av::dsp::subtractMean(features);
    double mean = 0.0;
    for (std::size_t i = 0; i < features.frames(); ++i) mean += features.row(i)[0];
    CHECK(std::abs(mean / static_cast<double>(features.frames())) < 1e-4);
}

TEST(mfcc_insensible_au_volume) {
    // c0 écarté : doubler le volume ne change (presque) pas les coefficients.
    const av::dsp::Mfcc mfcc;
    const auto quiet = chirp(0.1, 500, 900, 0.1f);
    const auto loud = chirp(0.1, 500, 900, 0.2f);
    std::vector<float> a(12), b(12);
    const float levelQuiet = mfcc.computeFrame(quiet.data(), a.data());
    const float levelLoud = mfcc.computeFrame(loud.data(), b.data());
    for (std::size_t k = 0; k < 12; ++k) CHECK(std::abs(a[k] - b[k]) < 1e-3f);
    CHECK(std::abs((levelLoud - levelQuiet) - 6.02f) < 0.05f);  // ×2 en amplitude = +6 dB
}

TEST(vad_rogne_le_silence) {
    const auto signal = concat({noise(0.5, 0.001f, 1), chirp(0.4, 300, 1200), noise(0.5, 0.001f, 2)});
    const auto trimmed = av::dsp::trimSilence(signal);
    // 0,4 s de son + au plus 2 × 50 ms de marge (et l'arrondi à 10 ms).
    CHECK(trimmed.size() >= 6400 && trimmed.size() <= 8200);
    CHECK(av::dsp::trimSilence(noise(1.0, 0.0001f, 3)).empty());
}

TEST(vad_fin_de_demande_et_delai) {
    using State = av::dsp::Endpointer::State;
    av::dsp::Endpointer ep;
    const auto speech = concat({noise(0.3, 0.001f, 4), chirp(0.6, 300, 1500), noise(1.0, 0.001f, 5)});
    CHECK(ep.feed(speech.data(), speech.size()) == State::Done);

    av::dsp::Endpointer silent;
    const auto quiet = noise(6.0, 0.001f, 6);
    CHECK(silent.feed(quiet.data(), quiet.size()) == State::Timeout);
}

TEST(mot_activation_detecte_le_bon_motif) {
    const av::dsp::Mfcc mfcc;
    std::vector<FeatureMatrix> templates;
    for (double seconds : {0.45, 0.5, 0.55}) {
        templates.push_back(av::makeTemplate(concat({noise(0.2, 0.001f, 7), chirp(seconds, 300, 2500), noise(0.2, 0.001f, 8)}), mfcc));
    }
    const auto loo = av::leaveOneOutDistances(templates, 0.25f);
    CHECK_EQ(loo.size(), std::size_t{3});

    av::WakeWordConfig config;
    config.threshold = 0.0f;  // sonde : ne déclenche jamais, on mesure les distances
    auto distanceFor = [&](const std::vector<float>& stream) {
        av::DtwWakeWordDetector probe(templates, config);
        probe.feed(stream.data(), stream.size());
        return probe.bestDistance();
    };
    const auto positive = concat({noise(1.0, 0.001f, 9), chirp(0.52, 300, 2500), noise(0.5, 0.001f, 10)});
    const auto negative = concat({noise(1.0, 0.001f, 11), chirp(0.5, 2500, 300), noise(0.5, 0.001f, 12)});
    const float dPos = distanceFor(positive);
    const float dNeg = distanceFor(negative);
    CHECK(dPos < dNeg);

    config.threshold = (dPos + dNeg) / 2.0f;
    av::DtwWakeWordDetector detector(templates, config);
    CHECK(detector.feed(positive.data(), positive.size()));
    detector.reset();
    CHECK(!detector.feed(negative.data(), negative.size()));
    // Le silence seul n'est jamais évalué (garde-fou de niveau).
    const auto silence = noise(2.0, 0.001f, 13);
    detector.reset();
    CHECK(!detector.feed(silence.data(), silence.size()));
    CHECK(std::isinf(detector.bestDistance()));
}

TEST(wav_ecriture_puis_lecture) {
    char path[] = "/tmp/kenny-wav-rt.XXXXXX";
    const int fd = mkstemp(path);
    if (fd == -1) throw std::runtime_error("mkstemp");
    close(fd);
    const std::vector<float> samples{0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 2.0f};
    av::writeWav(path, samples);
    const auto back = av::readWav(path);
    unlink(path);
    CHECK_EQ(back.size(), samples.size());
    for (std::size_t i = 0; i + 1 < samples.size(); ++i) CHECK(std::abs(back[i] - samples[i]) < 1e-4f);
    CHECK(std::abs(back.back() - 1.0f) < 1e-4f);  // 2.0 écrêté à 1.0
}

TEST(vad_bruit_de_fond_fort_nest_pas_de_la_parole) {
    // Pièce bruyante (≈ -35 dBFS) : un seuil fixe à -42 dB y verrait de la
    // parole en permanence. Le seuil adaptatif attend, puis abandonne.
    using State = av::dsp::Endpointer::State;
    av::dsp::Endpointer ep;
    const auto loudRoom = noise(6.0, 0.018f, 21);
    CHECK(ep.feed(loudRoom.data(), loudRoom.size()) == State::Timeout);
    CHECK(ep.noiseDb() > -40.0f && ep.noiseDb() < -30.0f);

    // Même pièce, quelqu'un parle nettement plus fort : début et fin détectés.
    av::dsp::Endpointer ep2;
    const auto speech = concat({noise(0.5, 0.018f, 22), chirp(0.6, 300, 1500, 0.3f), noise(1.0, 0.018f, 23)});
    CHECK(ep2.feed(speech.data(), speech.size()) == State::Done);

    // Le rognage ignore aussi ce bruit : il ne garde que le « mot ».
    const auto trimmed = av::dsp::trimSilence(speech);
    CHECK(trimmed.size() >= 9600 && trimmed.size() <= 11400);
}
