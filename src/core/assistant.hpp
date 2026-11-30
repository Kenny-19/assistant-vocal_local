#pragma once
// Orchestrateur : texte → intention → plan → exécution.
// Il ne connaît le système qu'à travers CommandRunner (injection de
// dépendance), donc il se teste avec un faux exécuteur.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/intent.hpp"
#include "system/command_runner.hpp"

namespace av {

struct Report {
    Intent intent;
    bool ok = false;                // demande comprise ET toutes les commandes réussies
    std::vector<std::string> log;   // étapes lisibles, pour l'affichage
};

class Assistant {
public:
    explicit Assistant(CommandRunner& runner, std::string documents = {})
        : runner_(runner), documents_(std::move(documents)) {}
    Report handle(std::string_view utterance);

private:
    CommandRunner& runner_;
    std::string documents_;
    std::string currentFolder_;
    std::string lastFolder_;
};

// Retour vocal court après une demande vocale (vide si rien à dire : les
// recherches et les erreurs de compréhension parlent déjà via le plan).
std::string spokenFeedback(const Report& report);

}  // namespace av
