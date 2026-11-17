// Point d'entrée en ligne de commande.
//
// Tant que la chaîne audio n'existe pas, l'assistant fonctionne en « mode
// texte » : on tape la phrase qu'on aurait dite. Tout le reste de la chaîne
// (analyse, plan, exécution) est déjà le vrai code.

#include <iostream>
#include <memory>
#include <string>
#include <string_view>

#include "core/assistant.hpp"
#include "system/command_runner.hpp"

namespace {

void printUsage() {
    std::cout <<
        "Usage : assistant [options]\n"
        "  --texte \"phrase\"   traite une seule phrase puis quitte\n"
        "  --simulation       affiche les commandes sans les exécuter\n"
        "  --micro            écoute le micro (pas encore implémenté)\n"
        "  --aide             affiche cette aide\n"
        "Sans --texte : boucle interactive, une phrase par ligne (Ctrl-D pour quitter).\n"
        "Exemple : assistant --simulation --texte \"Kenny, ouvre Chrome et cherche la meilleure équipe du monde\"\n";
}

int process(av::Assistant& assistant, const std::string& line) {
    const av::Report report = assistant.handle(line);
    for (const auto& entry : report.log) std::cout << "  • " << entry << '\n';
    std::cout << (report.ok ? "  ✓ fait\n" : "  ✗ non exécuté\n");
    return report.ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    bool simulate = false;
    bool micro = false;
    std::string text;
    bool hasText = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--simulation") {
            simulate = true;
        } else if (arg == "--micro") {
            micro = true;
        } else if (arg == "--texte" && i + 1 < argc) {
            text = argv[++i];
            hasText = true;
        } else if (arg == "--aide" || arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else {
            std::cerr << "Option inconnue : " << arg << "\n\n";
            printUsage();
            return 2;
        }
    }

    if (micro) {
        std::cerr << "Le mode micro n'est pas encore implémenté (voir docs/PLAN.md).\n";
        return 3;
    }

    std::unique_ptr<av::CommandRunner> runner;
    if (simulate) runner = std::make_unique<av::DryRunRunner>(&std::cout);
    else runner = std::make_unique<av::SpawnRunner>();
    av::Assistant assistant(*runner);

    if (hasText) return process(assistant, text);

    std::string line;
    while (std::cout << "Kenny ? > " << std::flush, std::getline(std::cin, line)) {
        if (!line.empty()) process(assistant, line);
    }
    std::cout << '\n';
    return 0;
}
