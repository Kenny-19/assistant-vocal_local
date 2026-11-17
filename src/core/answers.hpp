#pragma once
// Petite base de réponses locale : pour certaines requêtes connues,
// l'assistant donne aussi la réponse à voix haute (aucun accès réseau).

#include <optional>
#include <string>
#include <string_view>

namespace av {

// `query` doit déjà être normalisée (voir normalize()).
std::optional<std::string> lookupAnswer(std::string_view query);

}  // namespace av
