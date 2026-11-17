#pragma once
// Orchestrateur : texte → intention → plan → exécution.
// Il ne connaît le système qu'à travers CommandRunner (injection de
// dépendance), donc il se teste avec un faux exécuteur.

#include <string>
#include <string_view>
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
    explicit Assistant(CommandRunner& runner) : runner_(runner) {}
    Report handle(std::string_view utterance);

private:
    CommandRunner& runner_;
};

}  // namespace av
