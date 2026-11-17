#include "core/intent.hpp"
#include "test.hpp"

using av::IntentType;
using av::parseIntent;

TEST(intent_demo_chrome_recherche) {
    const auto i = parseIntent("Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde.");
    CHECK(i.type == IntentType::WebSearch);
    CHECK_EQ(i.app, std::string("Google Chrome"));
    CHECK_EQ(i.query, std::string("la meilleure equipe du monde"));
}

TEST(intent_recherche_avec_suffixes) {
    const auto i = parseIntent("recherche la météo sur Google s'il te plaît");
    CHECK(i.type == IntentType::WebSearch);
    CHECK_EQ(i.query, std::string("la meteo"));
}

TEST(intent_recherche_safari) {
    const auto i = parseIntent("cherche-moi des recettes sur Safari");
    CHECK(i.type == IntentType::WebSearch);
    CHECK_EQ(i.app, std::string("Safari"));
    CHECK_EQ(i.query, std::string("des recettes"));
}

TEST(intent_recherche_vide) {
    const auto i = parseIntent("Kenny, cherche");
    CHECK(i.type == IntentType::Unknown);
    CHECK(!i.reason.empty());
}

TEST(intent_ouvrir_application) {
    const auto i = parseIntent("Lance la calculatrice");
    // « la calculatrice » n'est pas dans la liste : l'article bloque.
    CHECK(i.type == IntentType::Unknown);
    const auto j = parseIntent("lance calculatrice");
    CHECK(j.type == IntentType::OpenApp);
    CHECK_EQ(j.app, std::string("Calculator"));
}

TEST(intent_application_inconnue) {
    const auto i = parseIntent("ouvre photoshop");
    CHECK(i.type == IntentType::Unknown);
    CHECK(i.reason.find("photoshop") != std::string::npos);
}

TEST(intent_seulement_mot_activation) {
    CHECK(parseIntent("Kenny ?").type == IntentType::Unknown);
    CHECK(parseIntent("").type == IntentType::Unknown);
}

TEST(intent_charabia) {
    CHECK(parseIntent("blablabla").type == IntentType::Unknown);
}
