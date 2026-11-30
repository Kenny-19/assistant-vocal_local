#include "test.hpp"
#include "core/assistant.hpp"

#include <unistd.h>
#include <stdexcept>
#include <filesystem>

namespace fs = std::filesystem;

// Seule l'ouverture graphique est simulée. mkdir s'exécute réellement.
class FolderTestRunner final : public av::CommandRunner {
public:
    av::RunResult run(const av::Command& command) override {
        if (command.argv.front() == "/bin/mkdir") return native.run(command);
        last = command;
        return {true, 0, {}};
    }

    av::Command last;
    av::SpawnRunner native;
};

TEST(dossiers_creation_reelle_et_reference_apres_echec) {
    char root[] = "/tmp/kenny-dossiers.XXXXXX";
    if (!mkdtemp(root)) throw std::runtime_error("Création du répertoire de test impossible");
    struct Cleanup {
        fs::path root;
        ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); }
    } cleanup{root};
    FolderTestRunner runner;
    av::Assistant session(runner, root);
    CHECK(!session.handle("ouvre-le").ok);
    CHECK(session.handle("Kenny, ouvre Documents").ok);
    CHECK(session.handle("Crée un dossier appelé Équipe A dedans.").ok);
    const auto equipe = fs::path(root) / "Équipe A";
    CHECK(fs::is_directory(equipe));
    // Un autre nom déjà présent doit échouer et laisser « le » référer à Équipe A.
    fs::create_directory(fs::path(root) / "Existant");
    CHECK(!session.handle("crée un dossier Existant").ok);
    CHECK(session.handle("ouvre-le").ok);
    CHECK_EQ(runner.last.argv.at(1), equipe.string());
    CHECK(session.handle("crée un dossier Démo dedans").ok);
    CHECK(fs::is_directory(equipe / "Démo"));
}

TEST(dossiers_refuse_les_chemins_et_creation_sans_contexte) {
    av::DryRunRunner runner;
    av::Assistant session(runner, "/exemple/Documents");
    CHECK(!session.handle("crée un dossier sans contexte").ok);
    CHECK(session.handle("ouvre le dossier Documents").ok);
    CHECK(!session.handle("crée un dossier ../ailleurs").ok);
    CHECK(!session.handle("crée un dossier ailleurs/dossier secret").ok);
    CHECK(!session.handle("crée un dossier dedans").ok);
    CHECK(session.handle("crée un dossier Projet A dedans").ok);
    CHECK_EQ(runner.executed().back().argv.at(1), std::string("/exemple/Documents/Projet A"));
}

TEST(retour_vocal_selon_le_resultat) {
    av::Report report;
    report.intent.type = av::IntentType::CreateFolder;
    report.intent.folderName = "Improving";
    report.ok = true;
    CHECK_EQ(av::spokenFeedback(report), std::string("Dossier créé : Improving"));
    report.ok = false;
    CHECK_EQ(av::spokenFeedback(report), std::string("La commande a échoué."));
    report.intent.type = av::IntentType::Unknown;
    CHECK(av::spokenFeedback(report).empty());  // le plan dit déjà la raison
    report.intent.type = av::IntentType::WebSearch;
    report.ok = true;
    CHECK(av::spokenFeedback(report).empty());
}
