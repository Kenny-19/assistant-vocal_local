#include "core/text.hpp"

#include <cctype>
#include <cstdio>

namespace av {

namespace {

// Lettres accentuées du français, encodées en UTF-8 sur deux octets
// (0xC3 suivi d'un second octet). On associe ce second octet à la lettre ASCII.
// Exemple : « é » = 0xC3 0xA9 → 'e'.
char foldLatin1Supplement(unsigned char second) {
    switch (second) {
        case 0xA0: case 0xA2: case 0xA4: case 0x80: case 0x82: case 0x84: return 'a';  // à â ä À Â Ä
        case 0xA7: case 0x87:                                               return 'c';  // ç Ç
        case 0xA8: case 0xA9: case 0xAA: case 0xAB:
        case 0x88: case 0x89: case 0x8A: case 0x8B:                         return 'e';  // è é ê ë
        case 0xAE: case 0xAF: case 0x8E: case 0x8F:                         return 'i';  // î ï
        case 0xB4: case 0xB6: case 0x94: case 0x96:                         return 'o';  // ô ö
        case 0xB9: case 0xBB: case 0xBC: case 0x99: case 0x9B: case 0x9C:   return 'u';  // ù û ü
        default:                                                            return ' ';
    }
}

}  // namespace

std::string normalize(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    bool pendingSpace = false;

    auto emit = [&](char c) {
        if (c == ' ') {
            pendingSpace = !out.empty();  // pas d'espace en tête
            return;
        }
        if (pendingSpace) out.push_back(' ');
        pendingSpace = false;
        out.push_back(c);
    };

    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto byte = static_cast<unsigned char>(input[i]);
        if (byte < 0x80) {
            if (std::isalnum(byte)) emit(static_cast<char>(std::tolower(byte)));
            else emit(' ');  // ponctuation, apostrophe, tiret…
        } else if (byte == 0xC3 && i + 1 < input.size()) {
            emit(foldLatin1Supplement(static_cast<unsigned char>(input[i + 1])));
            ++i;
        } else {
            // Autre séquence UTF-8 (œ, guillemets « », emoji…) : on saute
            // les octets de continuation (10xxxxxx) et on émet un espace.
            while (i + 1 < input.size() &&
                   (static_cast<unsigned char>(input[i + 1]) & 0xC0) == 0x80) {
                ++i;
            }
            emit(' ');
        }
    }
    return out;
}

bool startsWithWord(std::string_view text, std::string_view prefix) {
    if (text.substr(0, prefix.size()) != prefix) return false;
    return text.size() == prefix.size() || text[prefix.size()] == ' ';
}

std::string urlEncode(std::string_view input) {
    std::string out;
    out.reserve(input.size() * 3);
    for (char ch : input) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(ch);
        } else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

}  // namespace av
