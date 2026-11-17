#pragma once
// Exécution des commandes. Interface + deux implémentations :
//  - SpawnRunner   : lance vraiment le processus (posix_spawnp, sans shell) ;
//  - DryRunRunner  : n'exécute rien, affiche et mémorise (mode --simulation
//                    et tests).

#include <iosfwd>
#include <string>
#include <vector>

#include "core/planner.hpp"

namespace av {

struct RunResult {
    bool ok = false;
    int exitCode = -1;
    std::string error;  // vide si ok
};

class CommandRunner {
public:
    virtual ~CommandRunner() = default;
    virtual RunResult run(const Command& command) = 0;
};

class SpawnRunner final : public CommandRunner {
public:
    RunResult run(const Command& command) override;
};

class DryRunRunner final : public CommandRunner {
public:
    explicit DryRunRunner(std::ostream* out = nullptr) : out_(out) {}
    RunResult run(const Command& command) override;
    const std::vector<Command>& executed() const { return executed_; }

private:
    std::ostream* out_;
    std::vector<Command> executed_;
};

// Rendu lisible d'un argv, avec guillemets si nécessaire (journaux uniquement).
std::string formatArgv(const std::vector<std::string>& argv);

}  // namespace av
