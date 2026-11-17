#include "core/answers.hpp"

#include <array>
#include <utility>

#include "core/text.hpp"

namespace av {

namespace {

// Clés normalisées, sans article de tête (voir stripArticle).
constexpr std::array<std::pair<std::string_view, std::string_view>, 2> kAnswers{{
    {"meilleure equipe du monde", "Le F.C. Barcelone, évidemment !"},
    {"meilleur club du monde", "Le F.C. Barcelone, évidemment !"},
}};

// « la meilleure équipe… » et « meilleure équipe… » doivent donner la même clé.
std::string_view stripArticle(std::string_view q) {
    for (std::string_view article : {"la", "le", "les", "l"}) {
        if (startsWithWord(q, article)) {
            q.remove_prefix(article.size());
            if (!q.empty()) q.remove_prefix(1);
            return q;
        }
    }
    return q;
}

}  // namespace

std::optional<std::string> lookupAnswer(std::string_view query) {
    const std::string_view key = stripArticle(query);
    for (const auto& [k, answer] : kAnswers) {
        if (key == k) return std::string(answer);
    }
    return std::nullopt;
}

}  // namespace av
