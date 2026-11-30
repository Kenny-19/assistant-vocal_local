#include "core/assistant.hpp"
#include "core/planner.hpp"
#include "test.hpp"

using av::Command;
using av::Intent;
using av::IntentType;

namespace {

std::vector<std::string> argvOf(const Command& c) { return c.argv; }

std::string join(const std::vector<std::string>& v) {
    std::string s;
    for (const auto& x : v) s += "[" + x + "]";
    return s;
}

// Exécuteur factice qui échoue à la n-ième commande (pour tester les erreurs).
class FailingRunner final : public av::CommandRunner {
public:
    av::RunResult run(const Command&) override {
        ++calls;
        return {false, 1, "échec simulé"};
    }
    int calls = 0;
};

}  // namespace

TEST(plan_recherche_demo_avec_reponse_vocale) {
    Intent i;
    i.type = IntentType::WebSearch;
    i.app = "Google Chrome";
    i.query = "la meilleure equipe du monde";
    const auto plan = av::planActions(i);
    CHECK_EQ(plan.size(), std::size_t{2});
    CHECK_EQ(join(argvOf(plan.at(0))),
             std::string("[/usr/bin/open][-a][Google Chrome]"
                         "[https://www.google.com/search?q=la%20meilleure%20equipe%20du%20monde]"));
    CHECK_EQ(plan.at(1).argv.at(0), std::string("/usr/bin/say"));
    CHECK(plan.at(1).argv.back().find("Barcelone") != std::string::npos);
}

TEST(plan_injection_reste_un_argument) {
    Intent i;
    i.type = IntentType::WebSearch;
    i.app = "Google Chrome";
    i.query = "x; rm -rf ~";
    const auto plan = av::planActions(i);
    CHECK_EQ(plan.size(), std::size_t{1});
    CHECK_EQ(plan.at(0).argv.size(), std::size_t{4});
    CHECK_EQ(plan.at(0).argv.at(3), std::string("https://www.google.com/search?q=x%3B%20rm%20-rf%20~"));
}

TEST(plan_inconnu_previent_a_voix_haute) {
    Intent i;
    i.reason = "Je n'ai pas compris.";
    const auto plan = av::planActions(i);
    CHECK_EQ(plan.size(), std::size_t{1});
    CHECK_EQ(plan.at(0).argv.at(0), std::string("/usr/bin/say"));
}

TEST(assistant_bout_en_bout_simulation) {
    av::DryRunRunner runner;
    av::Assistant assistant(runner);
    const auto report = assistant.handle("Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde");
    CHECK(report.ok);
    CHECK_EQ(runner.executed().size(), std::size_t{2});
}

TEST(assistant_non_compris_nest_pas_ok) {
    av::DryRunRunner runner;
    av::Assistant assistant(runner);
    const auto report = assistant.handle("ouvre photoshop");
    CHECK(!report.ok);
    CHECK_EQ(runner.executed().size(), std::size_t{1});  // seulement le message vocal
}

TEST(assistant_sarrete_a_la_premiere_erreur) {
    FailingRunner runner;
    av::Assistant assistant(runner);
    const auto report = assistant.handle("cherche la meilleure equipe du monde");
    CHECK(!report.ok);
    CHECK_EQ(runner.calls, 1);  // le `say` n'est pas lancé après l'échec de `open`
}

TEST(formatArgv_guillemets) {
    CHECK_EQ(av::formatArgv({"open", "-a", "Google Chrome"}), std::string("open -a 'Google Chrome'"));
    CHECK_EQ(av::formatArgv({"say", "l'heure"}), std::string("say 'l'\\''heure'"));
}
