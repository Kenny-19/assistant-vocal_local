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

Loaded load(const std::string& modelsDir) {
    Loaded l;
    l.templates = loadTemplates(modelsDir, l.mfcc);
    l.config.threshold = loadThreshold(modelsDir, l.config.threshold);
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
    DtwWakeWordDetector detector(l.templates, config);
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < samples.size(); i += kBlock) {
        detector.feed(&samples[i], std::min(kBlock, samples.size() - i));
    }
    const auto stop = std::chrono::steady_clock::now();
    Pass p;
    p.best = detector.bestDistance();
    p.seconds = static_cast<double>(samples.size()) / kSampleRate;
    p.computeMs = std::chrono::duration<double, std::milli>(stop - start).count();
    return p;
}

}  // namespace

int detectInFile(const std::string& wavPath, const std::string& modelsDir, std::ostream& out) {
    const Loaded l = load(modelsDir);
    const auto samples = readWav(wavPath);
    DtwWakeWordDetector detector(l.templates, l.config);
    int detections = 0;
    for (std::size_t i = 0; i < samples.size(); i += kBlock) {
        if (detector.feed(&samples[i], std::min(kBlock, samples.size() - i))) {
            ++detections;
            out << "  « Kenny » détecté à " << std::fixed << std::setprecision(2)
                << static_cast<double>(i + kBlock) / kSampleRate << " s (distance "
                << std::setprecision(2) << detector.lastDistance() << " < seuil " << l.config.threshold << ")\n";
        }
    }
    if (detections == 0) {
        out << "  Pas de « Kenny » (meilleure distance " << std::fixed << std::setprecision(2)
            << detector.bestDistance() << ", seuil " << l.config.threshold << ")\n";
    }
    return detections > 0 ? 0 : 1;
}

int evaluateDirectory(const std::string& testDir, const std::string& modelsDir,
                      bool writeThreshold, std::ostream& out) {
    namespace fs = std::filesystem;
    const Loaded l = load(modelsDir);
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

    out << "Modèles : " << l.templates.size() << " · seuil actuel : " << std::fixed
        << std::setprecision(2) << l.config.threshold << "\n\n";
    out << std::left << std::setw(26) << "fichier" << std::setw(10) << "attendu"
        << std::setw(11) << "distance" << "décision (seuil actuel)\n";
    int errors = 0;
    for (const auto& r : rows) {
        const bool detected = r.best < l.config.threshold;
        const bool ok = detected == r.positive;
        if (!ok) ++errors;
        out << std::setw(26) << r.name << std::setw(10) << (r.positive ? "Kenny" : "rien")
            << std::setw(11) << std::setprecision(2) << r.best
            << (detected ? "détecté" : "ignoré") << (ok ? "" : "   ← ERREUR") << '\n';
    }
    out << "\nRésultat : " << (rows.size() - static_cast<std::size_t>(errors)) << '/' << rows.size()
        << " corrects avec le seuil actuel.\n";
    out << "Marge : positif le plus loin " << maxPositive << ", négatif le plus proche " << minNegative
        << (separable ? " → séparables.\n" : " → NON séparables (autre voix, bruit, ou modèles à réenregistrer).\n");
    out << "Seuil proposé : " << proposed << '\n';
    out << "Coût : " << std::setprecision(1) << computeMs << " ms de calcul pour " << audioSeconds
        << " s d'audio, soit " << std::setprecision(2) << (computeMs / 10.0 / audioSeconds)
        << " % d'un cœur (temps réel = 100 %).\n";

    if (writeThreshold) {
        std::ofstream file(modelsDir + "/seuil.txt");
        file << std::setprecision(3) << proposed << '\n';
        if (!file) {
            out << "Impossible d'écrire " << modelsDir << "/seuil.txt\n";
            return 2;
        }
        out << "Seuil enregistré dans " << modelsDir << "/seuil.txt\n";
    }
    return errors == 0 ? 0 : 1;
}

}  // namespace av
