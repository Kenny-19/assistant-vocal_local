#include "core/text.hpp"
#include "test.hpp"

using av::normalize;

TEST(normalize_minuscules_et_ponctuation) {
    CHECK_EQ(normalize("Ouvre Chrome, et cherche !"), std::string("ouvre chrome et cherche"));
}

TEST(normalize_retire_les_accents) {
    CHECK_EQ(normalize("équipe à Lubumbashi, ça démarre"),
             std::string("equipe a lubumbashi ca demarre"));
    CHECK_EQ(normalize("ÉLÈVE Où"), std::string("eleve ou"));
}

TEST(normalize_espaces_et_apostrophes) {
    CHECK_EQ(normalize("  s'il   te plaît  "), std::string("s il te plait"));
    CHECK_EQ(normalize(""), std::string(""));
    CHECK_EQ(normalize("?!"), std::string(""));
}

TEST(normalize_utf8_non_gere_devient_espace) {
    CHECK_EQ(normalize("«cœur»"), std::string("c ur"));
}

TEST(startsWithWord_respecte_les_frontieres) {
    CHECK(av::startsWithWord("ouvre chrome", "ouvre"));
    CHECK(av::startsWithWord("ouvre", "ouvre"));
    CHECK(!av::startsWithWord("ouvrez chrome", "ouvre"));
}

TEST(urlEncode_rfc3986) {
    CHECK_EQ(av::urlEncode("meilleure equipe"), std::string("meilleure%20equipe"));
    CHECK_EQ(av::urlEncode("a&b=c;rm -rf"), std::string("a%26b%3Dc%3Brm%20-rf"));
    CHECK_EQ(av::urlEncode("é"), std::string("%C3%A9"));
}
