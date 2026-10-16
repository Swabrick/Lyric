#include "Lyric/core/TextFold.hpp"

#include <cstdint>

namespace lyric::core {

namespace {

// Folded ASCII for U+00C0 .. U+017F (Latin-1 Supplement and Latin Extended-A);
// ' ' where there is no letter (multiplication/division signs, ...).
// Generated from Unicode decomposition data.
constexpr char kFold[] = "aaaaaaaceeeeiiiidnooooo ouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuytyaaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllll  llnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
static_assert(sizeof(kFold) - 1 == 192, "the fold table covers 192 code points");

// Decodes one UTF-8 code point starting at s[i]; advances i. Invalid bytes pass through as-is.
std::uint32_t nextCodePoint(const std::string& s, std::size_t& i) {
    const auto byte = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = byte(i);
    auto continuation = [&](std::size_t k) { return k < s.size() && (byte(k) & 0xC0) == 0x80; };
    if (c < 0x80) {
        ++i;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && continuation(i + 1)) {
        const std::uint32_t cp = ((c & 0x1Fu) << 6) | (byte(i + 1) & 0x3Fu);
        i += 2;
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && continuation(i + 1) && continuation(i + 2)) {
        const std::uint32_t cp = ((c & 0x0Fu) << 12) | ((byte(i + 1) & 0x3Fu) << 6) | (byte(i + 2) & 0x3Fu);
        i += 3;
        return cp;
    }
    if ((c & 0xF8) == 0xF0 && continuation(i + 1) && continuation(i + 2) && continuation(i + 3)) {
        const std::uint32_t cp = ((c & 0x07u) << 18) | ((byte(i + 1) & 0x3Fu) << 12) | ((byte(i + 2) & 0x3Fu) << 6) |
                                 (byte(i + 3) & 0x3Fu);
        i += 4;
        return cp;
    }
    ++i;
    return 0xFFFD;
}

void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool isWordChar(std::uint32_t cp) {
    if (cp < 0x80) {
        return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
    }
    return cp >= 0xC0;  // letters of other scripts count as word characters
}

} // namespace

std::string foldForSearch(const std::string& utf8) {
    std::string out;
    out.reserve(utf8.size());
    std::size_t i = 0;
    while (i < utf8.size()) {
        std::uint32_t cp = nextCodePoint(utf8, i);
        if (cp >= 0xC0 && cp < 0x180) {
            const char folded = kFold[cp - 0xC0];
            out += folded;
        } else if (cp < 0x80) {
            out += static_cast<char>((cp >= 'A' && cp <= 'Z') ? cp + 32 : cp);
        } else {
            appendUtf8(out, cp);
        }
    }
    return out;
}

std::vector<std::string> searchTokens(const std::string& utf8) {
    const std::string folded = foldForSearch(utf8);
    std::vector<std::string> tokens;
    std::string current;
    std::size_t i = 0;
    while (i < folded.size()) {
        const std::size_t start = i;
        const std::uint32_t cp = nextCodePoint(folded, i);
        if (isWordChar(cp)) {
            current.append(folded, start, i - start);
        } else if (!current.empty()) {
            tokens.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

} // namespace lyric::core
