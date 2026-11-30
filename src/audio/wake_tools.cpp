#include "audio/wake_tools.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <ostream>
#include <vector>

#include "audio/wake_word.hpp"
#include "audio/wav_file_source.hpp"

namespace av {

namespace {

constexpr std::size_t kBlock = 160;  // 10 ms, la taille de bloc typique du micro

// Un fichier enregistré est souvent rogné au ras de la parole ; au micro, il y
// a toujours du silence avant et après. On en ajoute 1 s de chaque côté pour
// évaluer dans les mêmes conditions que le flux réel.
std::vector<float> asStream(const std::vector<float>& samples) {
    std::vector<float> out(kSampleRate, 0.0f);
    out.insert(out.end(), samples.begin(), samples.end());
    out.insert(out.end(), kSampleRate, 0.0f);
    return out;
}

struct Loaded {
    dsp::Mfcc mfcc;
    std::vector<dsp::FeatureMatrix> templates;
    WakeWordConfig config;
};

Loaded load(const std::string& modelsDir, WakeAlgorithm algorithm) {
    Loaded l;
    l.templates = loadTemplates(modelsDir, l.mfcc);
    l.config.algorithm = algorithm;
    if (algorithm == WakeAlgorithm::Sliding) l.config.threshold = 1.5f;  // échelle de la v1
    l.config.threshold = loadThreshold(modelsDir, algorithm, l.config.threshold);
    return l;
}

struct Pass {
    float best = std::numeric_limits<float>::infinity();
    double seconds = 0.0;       // durée audio
    double computeMs = 0.0;     // temps de calcul total
};

// Passage « sonde » : seuil 0, ne déclenche jamais, garde la meilleure distance.
Pass probe(const Loaded& l, const std::vector<float>& samples) {
    WakeWordConfig config = l.config;
    config.threshold = 0.0f;
    const auto detector = makeDetector(l.templates, config);
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < samples.size(); i += kBlock) {
        detector->feed(&samples[i], std::min(kBlock, samples.size() - i));
    }
    const auto stop = std::chrono::steady_clock::now();
    Pass p;
    p.best = detector->bestDistance();
    p.seconds = static_cast<double>(samples.size()) / kSampleRate;
    p.computeMs = std::chrono::duration<double, std::milli>(stop - start).count();
    return p;
}

}  // namespace

int detectInFile(const std::string& wavPath, const std::string& modelsDir, WakeAlgorithm algorithm,
                 std::ostream& out) {
    const Loaded l = load(modelsDir, algorithm);
    const auto samples = readWav(wavPath);
    const auto detector = makeDetector(l.templates, l.config);
    int detections = 0;
    for (std::size_t i = 0; i < samples.size(); i += kBlock) {
        if (detector->feed(&samples[i], std::min(kBlock, samples.size() - i))) {
            ++detections;
            const Detection& d = *detector->lastDetection();
            out << "  « Kenny » détecté à " << std::fixed << std::setprecision(2)
                << static_cast<double>(i + kBlock) / kSampleRate << " s (score " << d.score << " < seuil "
                << l.config.threshold << ", modèle n° " << d.templateIndex + 1 << ", mot de "
                << d.frames * 10 << " ms)\n";
        }
    }
    if (detections == 0) {
        out << "  Pas de « Kenny » (meilleure distance " << std::fixed << std::setprecision(2)
            << detector->bestDistance() << ", seuil " << l.config.threshold << ")\n";
    }
    return detections > 0 ? 0 : 1;
}

int evaluateDirectory(const std::string& testDir, const std::string& modelsDir, WakeAlgorithm algorithm,
                      bool writeThreshold, std::ostream& out) {
    namespace fs = std::filesystem;
    const Loaded l = load(modelsDir, algorithm);
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(testDir)) {
        if (e.path().extension() == ".wav") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());

    float maxPositive = 0.0f, minNegative = std::numeric_limits<float>::infinity();
    double audioSeconds = 0.0, computeMs = 0.0;
    struct Row { std::string name; bool positive; float best; };
    std::vector<Row> rows;
    for (const auto& file : files) {
        const std::string name = file.stem().string();
        const bool positive = name.rfind("positif", 0) == 0;
        if (!positive && name.rfind("negatif", 0) != 0) continue;
        const Pass p = probe(l, asStream(readWav(file.string())));
        audioSeconds += p.seconds;
        computeMs += p.computeMs;
        rows.push_back({name, positive, p.best});
        if (positive) maxPositive = std::max(maxPositive, p.best);
        else minNegative = std::min(minNegative, p.best);
    }
    if (rows.empty()) {
        out << "Aucun fichier positif_*.wav ou negatif_*.wav dans " << testDir << '\n';
        return 2;
    }

    const bool separable = maxPositive < minNegative;
    // Seuil proposé : au milieu de la marge si elle existe ; sinon on
    // privilégie l'absence de fausse alerte (juste sous le négatif le plus proche).
    const float proposed = separable ? (maxPositive + minNegative) / 2.0f : minNegative * 0.98f;

    // En calibrage, on juge avec le seuil proposé (celui qui sera enregistré).
    const float threshold = writeThreshold ? proposed : l.config.threshold;
    out << "Algorithme : " << algorithmName(algorithm) << " · modèles : " << l.templates.size()
        << (writeThreshold ? " · seuil calibré : " : " · seuil actuel : ") << std::fixed
        << std::setprecision(2) << threshold << "\n\n";
    out << std::left << std::setw(26) << "fichier" << std::setw(10) << "attendu"
        << std::setw(11) << "score" << "décision\n";
    int errors = 0;
    for (const auto& r : rows) {
        const bool detected = r.best < threshold;
        const bool ok = detected == r.positive;
        if (!ok) ++errors;
        out << std::setw(26) << r.name << std::setw(10) << (r.positive ? "Kenny" : "rien")
            << std::setw(11) << std::setprecision(2) << r.best
            << (detected ? "détecté" : "ignoré") << (ok ? "" : "   ← ERREUR") << '\n';
    }
    out << "\nRésultat : " << (rows.size() - static_cast<std::size_t>(errors)) << '/' << rows.size()
        << " corrects avec le seuil " << threshold << ".\n";
    out << "Marge : positif le plus loin " << maxPositive << ", négatif le plus proche " << minNegative
        << (separable ? " → séparables.\n" : " → NON séparables (autre voix, bruit, ou modèles à réenregistrer).\n");
    out << "Seuil proposé : " << proposed << '\n';
    out << "Coût : " << std::setprecision(1) << computeMs << " ms de calcul pour " << audioSeconds
        << " s d'audio, soit " << std::setprecision(2) << (computeMs / 10.0 / audioSeconds)
        << " % d'un cœur (temps réel = 100 %).\n";

    if (writeThreshold) {
        const std::string path = thresholdFile(modelsDir, algorithm);
        std::ofstream file(path);
        file << std::setprecision(3) << proposed << '\n';
        if (!file) {
            out << "Impossible d'écrire " << path << '\n';
            return 2;
        }
        out << "Seuil enregistré dans " << path << '\n';
    }
    return errors == 0 ? 0 : 1;
}

}  // namespace av
