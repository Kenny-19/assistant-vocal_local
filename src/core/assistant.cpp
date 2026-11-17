#include "core/assistant.hpp"

#include "core/planner.hpp"

namespace av {

Report Assistant::handle(std::string_view utterance) {
    Report report;
    report.intent = parseIntent(utterance);
    const bool understood = report.intent.type != IntentType::Unknown;
    if (!understood) report.log.push_back("Non compris : " + report.intent.reason);

    bool allRan = true;
    for (const Command& command : planActions(report.intent)) {
        report.log.push_back(command.description);
        const RunResult result = runner_.run(command);
        if (!result.ok) {
            report.log.push_back("Erreur : " + result.error);
            allRan = false;
            break;  // on n'enchaîne pas sur un état incertain
        }
    }
    report.ok = understood && allRan;
    return report;
}

}  // namespace av
