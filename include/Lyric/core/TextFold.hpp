#pragma once

#include <string>
#include <vector>

namespace lyric::core {

/// Lower-cases UTF-8 text and strips accents from Latin letters, so "Beyoncé",
/// "BEYONCE" and "beyonce" all become "beyonce". Characters in other scripts
/// (Japanese, Cyrillic, ...) are kept as they are. Used for search keys and
/// for the query, so the two always meet in the same form.
std::string foldForSearch(const std::string& utf8);

/// Splits folded text into words on whitespace/punctuation.
std::vector<std::string> searchTokens(const std::string& utf8);

} // namespace lyric::core
