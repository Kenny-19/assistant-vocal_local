// Point d'entrée en ligne de commande.
//
// Modes :
//   texte      : on tape la phrase qu'on aurait dite (reproductible, sans micro) ;
//   micro      : « Kenny ? » détecté par MFCC + DTW, demande transcrite ;
//   outils     : détecter / évaluer / calibrer sur des WAV, enregistrer des modèles.

#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>

#include "audio/mac_voice.hpp"
#include "audio/wake_tools.hpp"
#include "core/assistant.hpp"
#include "system/command_runner.hpp"

namespace {

void printUsage() {
    std::cout <<
        "Usage : assistant [options]\n"
        "\n"
        "Demandes :\n"
        "  --texte \"phrase\"        traite une seule phrase puis quitte\n"
        "  (sans option)           boucle interactive, une phrase par ligne (Ctrl-D pour quitter)\n"
        "  --micro                 écoute « Kenny ? » puis la demande (macOS)\n"
        "  --simulation            affiche les commandes sans les exécuter\n"
        "\n"
        "Mot d'activation :\n"
        "  --modeles DOSSIER       gabarits « Kenny » (défaut : modeles)\n"
        "  --enregistrer DOSSIER N PREFIXE   enregistre N mots au micro (ex. modeles 6 kenny)\n"
        "  --detecter FICHIER.wav  cherche « Kenny » dans un fichier\n"
        "  --evaluer DOSSIER       mesure le détecteur sur positif_*.wav / negatif_*.wav\n"
        "  --calibrer DOSSIER      comme --evaluer, puis enregistre le seuil proposé\n"
        "  --algo flux|fenetres    détecteur : DTW en flux (défaut) ou fenêtres glissantes (v1)\n"
        "  --local-uniquement      refuse la transcription via les serveurs Apple\n"
        "  --verbeux               affiche niveau sonore et distance chaque seconde\n"
        "\n"
        "Exemple : assistant --simulation --texte \"Kenny, ouvre Chrome et cherche la meilleure équipe du monde\"\n";
}

int process(av::Assistant& assistant, const std::string& line) {
    const av::Report report = assistant.handle(line);
    for (const auto& entry : report.log) std::cout << "  • " << entry << '\n';
    std::cout << (report.ok ? "  ✓ fait\n" : "  ✗ non exécuté\n");
    return report.ok ? 0 : 1;
}

int run(int argc, char** argv) {
    bool simulate = false, micro = false, hasText = false;
    std::string text, detectFile, evaluateDir, recordDir, recordPrefix;
    bool calibrate = false;
    int recordCount = 0;
    av::VoiceOptions voice;

    auto needs = [&](int i, int count) {
        if (i + count >= argc) throw std::invalid_argument(std::string("Argument manquant après ") + argv[i]);
    };
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--simulation") {
            simulate = true;
        } else if (arg == "--micro") {
            micro = true;
        } else if (arg == "--texte") {
            needs(i, 1);
            text = argv[++i];
            hasText = true;
        } else if (arg == "--modeles") {
            needs(i, 1);
            voice.modelsDir = argv[++i];
        } else if (arg == "--detecter") {
            needs(i, 1);
            detectFile = argv[++i];
        } else if (arg == "--evaluer" || arg == "--calibrer") {
            needs(i, 1);
            calibrate = arg == "--calibrer";
            evaluateDir = argv[++i];
        } else if (arg == "--enregistrer") {
            needs(i, 3);
            recordDir = argv[++i];
            recordCount = std::atoi(argv[++i]);
            recordPrefix = argv[++i];
            if (recordCount <= 0 || recordCount > 50) throw std::invalid_argument("N doit être entre 1 et 50.");
        } else if (arg == "--algo") {
            needs(i, 1);
            const auto algo = av::parseAlgorithm(argv[++i]);
            if (!algo) throw std::invalid_argument("--algo attend « flux » ou « fenetres ».");
            voice.algorithm = *algo;
        } else if (arg == "--local-uniquement") {
            voice.strictLocal = true;
        } else if (arg == "--verbeux") {
            voice.verbose = true;
        } else if (arg == "--aide" || arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else {
            std::cerr << "Option inconnue : " << arg << "\n\n";
            printUsage();
            return 2;
        }
    }

    if (!detectFile.empty()) return av::detectInFile(detectFile, voice.modelsDir, voice.algorithm, std::cout);
    if (!evaluateDir.empty()) {
        return av::evaluateDirectory(evaluateDir, voice.modelsDir, voice.algorithm, calibrate, std::cout);
    }
    if (!recordDir.empty()) return av::recordOnMac(recordDir, recordCount, recordPrefix);
    if (micro && hasText) {
        std::cerr << "Choisis --micro ou --texte.\n";
        return 2;
    }

    std::unique_ptr<av::CommandRunner> runner;
    if (simulate) runner = std::make_unique<av::DryRunRunner>(&std::cout);
    else runner = std::make_unique<av::SpawnRunner>();
    const char* home = std::getenv("HOME");
    av::Assistant assistant(*runner, home && *home ? std::string(home) + "/Documents" : "");

    if (micro) return av::listenOnMac(assistant, *runner, voice);
    if (hasText) return process(assistant, text);

    std::string line;
    while (std::cout << "Kenny ? > " << std::flush, std::getline(std::cin, line)) {
        if (!line.empty()) process(assistant, line);
    }
    std::cout << '\n';
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    // Toute erreur (WAV invalide, dossier absent…) devient un message clair
    // et un code de sortie, jamais un plantage.
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Erreur : " << e.what() << '\n';
        return 2;
    }
}
