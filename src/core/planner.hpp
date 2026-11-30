#pragma once
// Planification : Intent → liste de commandes système à exécuter.
//
// Fonction pure : elle ne lance rien, elle décrit. C'est ce qui permet de
// tester la logique sans ouvrir Chrome à chaque test, et c'est une barrière
// de sécurité : chaque commande est un tableau d'arguments (argv) construit
// ici, jamais une chaîne passée à un shell. Une requête comme
// « x; rm -rf ~ » reste un simple argument, encodé dans l'URL.

#include <string>
#include <vector>

#include "core/intent.hpp"

namespace av {

struct Command {
    std::vector<std::string> argv;  // argv[0] = chemin absolu du programme (pas de PATH)
    std::string description;        // pour les journaux et le mode simulation
};

// Voix française de macOS utilisée par `say`.
inline constexpr const char* kVoice = "Thomas";

// `folderPath` : chemin absolu résolu par l'Assistant pour les intentions
// sur les dossiers (OpenDocuments, OpenLastFolder, CreateFolder).
std::vector<Command> planActions(const Intent& intent, const std::string& folderPath = {});

}  // namespace av
