#pragma once
// Analyse d'intention : transforme une phrase transcrite en une intention
// structurée. Analyseur à règles (mots-clés), volontairement simple :
// prévisible, testable, et explicable en défense. Pas de modèle de langage.

#include <string>
#include <string_view>

namespace av {

enum class IntentType {
    OpenApp,    // « ouvre Safari »
    WebSearch,  // « ouvre Chrome et cherche X », « cherche X »
    OpenDocuments,   // « ouvre Documents »
    CreateFolder,    // « crée un dossier appelé X dedans »
    OpenLastFolder,  // « ouvre-le » : dernier dossier ouvert ou créé
    Unknown,    // non compris : `reason` explique pourquoi
};

struct Intent {
    IntentType type = IntentType::Unknown;
    std::string app;     // nom macOS de l'application (« Google Chrome »)
    std::string query;   // requête de recherche (WebSearch)
    std::string folderName;  // nom du dossier à créer (casse et accents conservés)
    std::string reason;  // message d'erreur lisible (Unknown)
};

// Le mot d'activation, retiré du début de la phrase s'il y est encore.
inline constexpr std::string_view kWakeWord = "kenny";

// `utterance` : texte brut (UTF-8) issu de la reconnaissance vocale ou tapé.
Intent parseIntent(std::string_view utterance);

}  // namespace av
