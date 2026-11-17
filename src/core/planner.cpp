#include "core/planner.hpp"

#include "core/answers.hpp"
#include "core/text.hpp"

namespace av {

namespace {

Command speak(std::string sentence) {
    return {{"say", "-v", kVoice, sentence}, "Dire : " + sentence};
}

}  // namespace

std::vector<Command> planActions(const Intent& intent) {
    switch (intent.type) {
        case IntentType::OpenApp:
            return {{{"open", "-a", intent.app}, "Ouvrir " + intent.app}};

        case IntentType::WebSearch: {
            std::vector<Command> plan;
            const std::string url = "https://www.google.com/search?q=" + urlEncode(intent.query);
            plan.push_back({{"open", "-a", intent.app, url},
                            "Chercher « " + intent.query + " » dans " + intent.app});
            if (auto answer = lookupAnswer(intent.query)) plan.push_back(speak(*answer));
            return plan;
        }

        case IntentType::Unknown:
            // Retour vocal : l'utilisateur doit savoir que rien n'a été fait.
            return {speak(intent.reason)};
    }
    return {};  // inatteignable, mais certains compilateurs l'exigent
}

}  // namespace av
