#include "system/command_runner.hpp"

#include <spawn.h>
#include <sys/wait.h>

#include <cerrno>
#include <cstring>
#include <ostream>

extern char** environ;

namespace av {

RunResult SpawnRunner::run(const Command& command) {
    if (command.argv.empty()) return {false, -1, "commande vide"};

    // posix_spawnp attend un tableau de char* terminé par nullptr.
    std::vector<char*> argv;
    argv.reserve(command.argv.size() + 1);
    for (const auto& arg : command.argv) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);

    pid_t pid = 0;
    const int err = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);
    if (err != 0) {
        return {false, -1, "impossible de lancer " + command.argv[0] + " : " + std::strerror(err)};
    }

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) return {false, -1, std::string("waitpid : ") + std::strerror(errno)};
    }
    if (!WIFEXITED(status)) return {false, -1, command.argv[0] + " interrompu par un signal"};

    const int code = WEXITSTATUS(status);
    if (code != 0) {
        return {false, code, command.argv[0] + " a échoué (code " + std::to_string(code) + ")"};
    }
    return {true, 0, {}};
}

RunResult DryRunRunner::run(const Command& command) {
    executed_.push_back(command);
    if (out_) *out_ << "[simulation] " << formatArgv(command.argv) << '\n';
    return {true, 0, {}};
}

std::string formatArgv(const std::vector<std::string>& argv) {
    std::string out;
    for (const auto& arg : argv) {
        if (!out.empty()) out += ' ';
        if (arg.find_first_of(" '\"") == std::string::npos && !arg.empty()) {
            out += arg;
        } else {
            out += '\'';
            for (char c : arg) out += (c == '\'') ? std::string("'\\''") : std::string(1, c);
            out += '\'';
        }
    }
    return out;
}

}  // namespace av
