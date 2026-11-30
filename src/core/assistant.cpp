#include "core/assistant.hpp"

#include "core/planner.hpp"

namespace av {

Report Assistant::handle(std::string_view utterance) {
    Report report;
    report.intent = parseIntent(utterance);
    std::string target;
    const auto type = report.intent.type;
    if (type == IntentType::OpenDocuments) target = documents_;
    if (type == IntentType::OpenLastFolder) target = lastFolder_;
    if (type == IntentType::CreateFolder && !currentFolder_.empty()) {
        target = currentFolder_ + "/" + report.intent.folderName;
    }
    if ((type == IntentType::OpenDocuments || type == IntentType::OpenLastFolder ||
         type == IntentType::CreateFolder) && target.empty()) {
        report.intent.type = IntentType::Unknown;
        report.intent.reason = type == IntentType::OpenDocuments
            ? "Le dossier Documents est introuvable." : "Ouvre d'abord le dossier Documents.";
    }
    const bool understood = report.intent.type != IntentType::Unknown;
    if (!understood) report.log.push_back("Non compris : " + report.intent.reason);

    bool allRan = true;
    for (const Command& command : planActions(report.intent, target)) {
        report.log.push_back(command.description);
        const RunResult result = runner_.run(command);
        if (!result.ok) {
            report.log.push_back("Erreur : " + result.error);
            allRan = false;
            break;  // on n'enchaîne pas sur un état incertain
        }
    }
    report.ok = understood && allRan;
    if (report.ok && !target.empty()) {
        lastFolder_ = target;
        if (type != IntentType::CreateFolder) currentFolder_ = target;
    }
    return report;
}

std::string spokenFeedback(const Report& report) {
    const IntentType type = report.intent.type;
    if (!report.ok && type != IntentType::Unknown) return "La commande a échoué.";
    if (!report.ok) return {};
    if (type == IntentType::CreateFolder) return "Dossier créé : " + report.intent.folderName;
    if (type == IntentType::OpenDocuments || type == IntentType::OpenLastFolder) return "Dossier ouvert.";
    return {};
}

}  // namespace av
