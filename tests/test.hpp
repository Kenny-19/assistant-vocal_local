#pragma once
// Mini-framework de test maison (~40 lignes), pour ne rien télécharger.
// Principe : chaque TEST(nom) s'enregistre dans une liste globale avant
// main() grâce au constructeur d'un objet statique ; test_main.cpp les
// exécute tous. CHECK n'arrête pas le test, il compte l'échec.

#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace test {

struct Case {
    std::string name;
    std::function<void()> body;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;  // initialisée au premier appel : ordre garanti
    return cases;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(std::string name, std::function<void()> body) {
        registry().push_back({std::move(name), std::move(body)});
    }
};

}  // namespace test

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2(a, b)

#define TEST(name)                                                              \
    static void name();                                                         \
    static const test::Registrar TEST_CONCAT(registrar_, name){#name, name};    \
    static void name()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            ++test::failures();                                                 \
            std::cerr << "    " << __FILE__ << ':' << __LINE__                  \
                      << " : CHECK(" #cond ") a échoué\n";                      \
        }                                                                       \
    } while (0)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        const auto& va_ = (a);                                                  \
        const auto& vb_ = (b);                                                  \
        if (!(va_ == vb_)) {                                                    \
            ++test::failures();                                                 \
            std::cerr << "    " << __FILE__ << ':' << __LINE__ << " : "         \
                      << #a " == " #b "\n      obtenu  : " << va_               \
                      << "\n      attendu : " << vb_ << '\n';                   \
        }                                                                       \
    } while (0)
