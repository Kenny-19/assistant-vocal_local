#include "system/command_runner.hpp"

#include <ostream>

namespace av {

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
