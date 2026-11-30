#include "core/intent.hpp"

#include <array>
#include <regex>
#include <utility>

#include "core/text.hpp"

namespace av {

namespace {

// Liste blanche : seules ces applications peuvent être ouvertes.
// Clé = forme normalisée prononcée, valeur = nom de l'application macOS.
constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kApps{{
    {"google chrome", "Google Chrome"},
    {"chrome", "Google Chrome"},
    {"safari", "Safari"},
    {"terminal", "Terminal"},
    {"calculatrice", "Calculator"},
    {"musique", "Music"},
    {"notes", "Notes"},
    {"finder", "Finder"},
    {"calendrier", "Calendar"},
}};

constexpr std::array<std::string_view, 3> kOpenVerbs{"ouvre", "lance", "demarre"};
constexpr std::array<std::string_view, 3> kSearchVerbs{"recherche", "cherche", "trouve"};
// Fins de phrase qui ne font pas partie de la requête.
constexpr std::array<std::string_view, 7> kSearchSuffixes{
    " s il te plait", " sur internet", " sur google", " sur le web",
    " sur chrome", " sur safari", " dans chrome"};

// Position du mot `word` dans `text`, en respectant les frontières de mots
// (« cherche » ne doit pas être trouvé dans « recherche »).
std::size_t findWord(std::string_view text, std::string_view word) {
    for (std::size_t pos = text.find(word); pos != std::string_view::npos;
         pos = text.find(word, pos + 1)) {
        const bool leftOk = pos == 0 || text[pos - 1] == ' ';
        const std::size_t end = pos + word.size();
        const bool rightOk = end == text.size() || text[end] == ' ';
        if (leftOk && rightOk) return pos;
    }
    return std::string_view::npos;
}

std::string_view stripPrefixWord(std::string_view text, std::string_view word) {
    if (!startsWithWord(text, word)) return text;
    text.remove_prefix(word.size());
    if (!text.empty()) text.remove_prefix(1);  // l'espace
    return text;
}

// Retire en boucle les suffixes parasites (« … sur google s il te plait »).
std::string_view stripSuffixes(std::string_view text) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto suffix : kSearchSuffixes) {
            if (text.size() >= suffix.size() &&
                text.substr(text.size() - suffix.size()) == suffix) {
                text.remove_suffix(suffix.size());
                changed = true;
            }
        }
    }
    return text;
}

const std::string_view* lookupApp(std::string_view spoken) {
    for (const auto& [key, name] : kApps) {
        if (spoken == key) return &name;
    }
    return nullptr;
}

Intent unknown(std::string reason) {
    Intent intent;
    intent.reason = std::move(reason);
    return intent;
}

}  // namespace

Intent parseIntent(std::string_view utterance) {
    const std::string normalized = normalize(utterance);
    std::string_view text = stripPrefixWord(normalized, kWakeWord);

    if (text.empty()) return unknown("Je n'ai rien entendu après le mot d'activation.");

    Intent folder;
    if (text == "ouvre documents" || text == "ouvre le dossier documents") {
        folder.type = IntentType::OpenDocuments;
        return folder;
    }
    if (text == "ouvre le") {
        folder.type = IntentType::OpenLastFolder;
        return folder;
    }
    if (startsWithWord(text, "cree un dossier")) {
        // Extraire le nom dans la phrase originale pour conserver casse et accents.
        // On accepte un seul composant de chemin, sans séparateurs ni caractères de contrôle.
        static const std::regex namePattern(
            R"(^[ ]*(?:kenny[ ,:?!.-]+)?cr(?:é|É|e)e[ ]+un[ ]+dossier[ ]+(?:(?:appelé|appelée|nommé|nommée)[ ]+)?([^/\\:*?"<>|.[:cntrl:]]+?)(?:[ ]+dedans)?[.!]?[ ]*$)",
            std::regex::icase);
        const std::string raw(utterance);
        std::smatch match;
        if (!std::regex_match(raw, match, namePattern)) {
            return unknown("Donne un nom simple au dossier.");
        }
        auto name = match[1].str();
        name.erase(name.find_last_not_of(' ') + 1);
        if (normalize(name).empty() || normalize(name) == "dedans" || name.size() > 255) {
            return unknown("Quel nom dois-je donner au dossier ?");
        }
        folder.type = IntentType::CreateFolder;
        folder.folderName = std::move(name);
        return folder;
    }

    // 1. Recherche : un verbe de recherche n'importe où dans la phrase.
    for (auto verb : kSearchVerbs) {
        const std::size_t pos = findWord(text, verb);
        if (pos == std::string_view::npos) continue;

        std::string_view query = text.substr(pos + verb.size());
        if (!query.empty()) query.remove_prefix(1);
        query = stripPrefixWord(query, "moi");  // « cherche-moi … »
        query = stripSuffixes(query);
        if (query.empty()) return unknown("Que dois-je chercher ?");

        Intent intent;
        intent.type = IntentType::WebSearch;
        intent.query = std::string(query);
        // Navigateur : Safari s'il est nommé, Chrome par défaut.
        intent.app = findWord(text, "safari") != std::string_view::npos ? "Safari"
                                                                         : "Google Chrome";
        return intent;
    }

    // 2. Ouverture : la phrase commence par un verbe d'ouverture.
    for (auto verb : kOpenVerbs) {
        if (!startsWithWord(text, verb)) continue;
        std::string_view spoken = stripPrefixWord(text, verb);
        spoken = stripSuffixes(spoken);
        if (spoken.empty()) return unknown("Quelle application dois-je ouvrir ?");
        if (const auto* name = lookupApp(spoken)) {
            Intent intent;
            intent.type = IntentType::OpenApp;
            intent.app = std::string(*name);
            return intent;
        }
        return unknown("Je ne connais pas l'application « " + std::string(spoken) + " ».");
    }

    return unknown("Je n'ai pas compris la demande « " + std::string(text) + " ».");
}

}  // namespace av
