#pragma once
// Outils texte purs (sans effet de bord), donc faciles à tester.
//
// La reconnaissance vocale renvoie du texte « sale » : majuscules, accents,
// ponctuation (« Ouvre Chrome, et cherche… »). On le ramène à une forme
// canonique avant d'analyser l'intention.

#include <string>
#include <string_view>

namespace av {

// Minuscules ASCII, accents français retirés (é→e, ç→c…), ponctuation
// remplacée par des espaces, espaces multiples fusionnés, bords rognés.
// Entrée attendue : UTF-8. Les caractères non gérés sont remplacés par un espace.
std::string normalize(std::string_view input);

// Vrai si `text` commence par `prefix` suivi d'une fin ou d'un espace
// (« ouvre » correspond à « ouvre chrome » mais pas à « ouvrez »).
bool startsWithWord(std::string_view text, std::string_view prefix);

// Encodage « pourcent » (RFC 3986) pour placer une requête dans une URL :
// les caractères non réservés restent, l'espace devient %20, le reste %XX.
std::string urlEncode(std::string_view input);

}  // namespace av
