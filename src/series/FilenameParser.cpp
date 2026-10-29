#include "Lyric/series/FilenameParser.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <cctype>
#include <filesystem>
#include <regex>
#include <vector>

namespace lyric::series {

namespace {

// One filename style. A group index of 0 means "this style has no such
// part". The regexes are built once (std::regex construction is slow) and
// tried in priority order - most specific first, so that e.g. "S01E05"
// is never mistaken for a bare episode number.
struct Pattern {
    std::regex regex;
    int seasonGroup;
    int episodeGroup;
    int episodeEndGroup;
    bool absolute;
};

const std::vector<Pattern>& patterns() {
    // `(?:^|[^A-Za-z0-9])` at the front means "start of name or a
    // non-alphanumeric character" - this stands in for a lookbehind,
    // which std::regex doesn't support. It stops us matching in the middle
    // of a word or a number (e.g. the "20x10" inside "1920x1080").
    static const std::vector<Pattern> kPatterns = [] {
        constexpr auto flags = std::regex::ECMAScript | std::regex::icase;
        std::vector<Pattern> list;

        // S01E05, s3-e2, S01.E05, S01E05E06, S01E05-E06
        list.push_back({std::regex(
            R"((?:^|[^A-Za-z0-9])S(\d{1,2})[ ._-]*E(\d{1,3})(?:-?E(\d{1,3}))?(?![0-9]))", flags),
            1, 2, 3, false});

        // Season 2 Episode 3
        list.push_back({std::regex(
            R"((?:^|[^A-Za-z0-9])Season[ ._-]*(\d{1,2})[ ._-]*Episode[ ._-]*(\d{1,3})(?![0-9]))", flags),
            1, 2, 0, false});

        // 1x05  (episode needs 2+ digits so "5x1" style noise is ignored)
        list.push_back({std::regex(
            R"((?:^|[^A-Za-z0-9])(\d{1,2})x(\d{2,3})(?![0-9]))", flags),
            1, 2, 0, false});

        // "[Group]_Show_-_05_1080p", "Show - 05v2 [1080p]".
        // The lookahead demands the number ends at a separator, so
        // "Show - 1080p" is not read as episode 108.
        list.push_back({std::regex(
            R"([ ._]-[ ._]+(\d{2,3})(?:v\d)?(?=[ ._\[\(-]|$))", flags),
            0, 1, 0, true});

        // "Show Ep 05", "Show Episode 5", "Show E05"
        list.push_back({std::regex(
            R"((?:^|[^A-Za-z0-9])(?:Episode|Ep|E)[ ._-]*(\d{1,3})(?![0-9]))", flags),
            0, 1, 0, true});

        return list;
    }();
    return kPatterns;
}

std::string trim(const std::string& text, const std::string& chars) {
    const auto first = text.find_first_not_of(chars);
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(chars);
    return text.substr(first, last - first + 1);
}

// "[Trix] Demon Slayer " -> "Demon Slayer"; "The-Boondocks" ->
// "The Boondocks"; "[Group]_Show" -> "Show".
std::string cleanShowName(const std::string& raw) {
    // Drop [release group] / [hash] / (year) tags entirely.
    static const std::regex kTags(R"(\[[^\]]*\]|\([^)]*\))");
    std::string text = trim(std::regex_replace(raw, kTags, ""), " ");

    // Names with no spaces at all ("The-Boondocks", "Show.Name",
    // "Show_Name") use punctuation AS the word separator. Names that
    // already have spaces keep their hyphens ("Spider-Man").
    const bool punctuationIsSeparator = text.find(' ') == std::string::npos;
    for (char& c : text) {
        if (c == '.' || c == '_' || (punctuationIsSeparator && c == '-')) {
            c = ' ';
        }
    }

    // Collapse runs of spaces.
    std::string collapsed;
    for (char c : text) {
        if (c == ' ' && !collapsed.empty() && collapsed.back() == ' ') {
            continue;
        }
        collapsed.push_back(c);
    }

    return trim(collapsed, " -_.");
}

int toInt(const std::string& digits) {
    // Callers only pass 1-3 digit strings the regexes already validated,
    // so this cannot overflow or throw.
    return std::stoi(digits);
}

} // namespace

std::optional<ParsedEpisode> parseFilename(const std::string& filenameOrPath) {
    const std::string name = lyric::core::pathToUtf8(lyric::core::pathFromUtf8(filenameOrPath).filename());

    for (const Pattern& pattern : patterns()) {
        std::smatch match;
        if (!std::regex_search(name, match, pattern.regex)) {
            continue;
        }

        ParsedEpisode result;
        result.absoluteNumbering = pattern.absolute;
        result.episode = toInt(match[static_cast<size_t>(pattern.episodeGroup)].str());

        if (pattern.seasonGroup != 0) {
            result.season = toInt(match[static_cast<size_t>(pattern.seasonGroup)].str());
        }

        if (pattern.episodeEndGroup != 0) {
            const auto& endMatch = match[static_cast<size_t>(pattern.episodeEndGroup)];
            if (endMatch.matched) {
                const int end = toInt(endMatch.str());
                if (end > result.episode) {
                    result.episodeEnd = end;
                }
            }
        }

        // Everything before the marker is the title.
        result.showName = cleanShowName(name.substr(0, static_cast<size_t>(match.position(0))));
        return result;
    }

    return std::nullopt;
}

std::optional<int> parseSeasonFolder(const std::string& folderName) {
    const std::string name = trim(folderName, " ");

    static const std::regex kSeason(R"(^(?:Season|Series|S)[ ._-]*(\d{1,2})$)",
                                    std::regex::ECMAScript | std::regex::icase);
    static const std::regex kSpecials(R"(^Specials?$)",
                                      std::regex::ECMAScript | std::regex::icase);

    std::smatch match;
    if (std::regex_match(name, match, kSeason)) {
        return toInt(match[1].str());
    }
    if (std::regex_match(name, kSpecials)) {
        return 0;
    }
    return std::nullopt;
}

std::string normaliseShowKey(const std::string& showName) {
    std::string key;
    for (unsigned char c : showName) {
        if (std::isalnum(c)) {
            key.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return key;
}

} // namespace lyric::series
