#include "Lyric/core/Lyrics.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace lyric::core {

namespace {

std::string trim(const std::string& s) {
    std::size_t begin = 0;
    std::size_t end = s.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(s[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(begin, end - begin);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Parses "mm:ss", "mm:ss.xx", "mm:ss.xxx" or "mm:ss:xx" (the inside of [..] or <..>).
// Returns nullopt if it isn't a timestamp, which is how [ti:Title] is told apart.
std::optional<double> parseTimestamp(const std::string& s) {
    if (s.empty() || !std::isdigit(static_cast<unsigned char>(s.front()))) {
        return std::nullopt;
    }
    const std::size_t firstColon = s.find(':');
    if (firstColon == std::string::npos || firstColon == 0) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < firstColon; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
            return std::nullopt;
        }
    }
    const double minutes = std::stod(s.substr(0, firstColon));

    // The rest is seconds, optionally followed by a fraction after '.' or ':'.
    std::string rest = s.substr(firstColon + 1);
    std::string secondsPart = rest;
    std::string fractionPart;
    const std::size_t separator = rest.find_first_of(".:");
    if (separator != std::string::npos) {
        secondsPart = rest.substr(0, separator);
        fractionPart = rest.substr(separator + 1);
    }
    if (secondsPart.empty() || secondsPart.size() > 2) {
        return std::nullopt;
    }
    for (char c : secondsPart + fractionPart) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
    }
    double seconds = std::stod(secondsPart);
    if (!fractionPart.empty()) {
        seconds += std::stod("0." + fractionPart);  // "5" = .5, "05" = .05, "050" = .050
    }
    return minutes * 60.0 + seconds;
}

// Removes enhanced-LRC word stamps such as <00:12.30> from a text line.
std::string stripWordStamps(const std::string& text) {
    std::string out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '<') {
            const std::size_t close = text.find('>', i);
            if (close != std::string::npos && parseTimestamp(text.substr(i + 1, close - i - 1))) {
                i = close + 1;
                continue;
            }
        }
        out += text[i++];
    }
    return trim(out);
}

// A whole line that is an LRC header such as "[ti:Title]" or "[offset:+300]".
// Section markers like "[Chorus]" have no colon and are real lyric text.
bool isLrcMetadataLine(const std::string& line) {
    if (line.size() < 4 || line.front() != '[' || line.back() != ']') {
        return false;
    }
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos) {
        return false;
    }
    static const char* const kKeys[] = {"ti", "ar", "al", "au", "by", "length", "offset", "re", "ve", "tool", "#"};
    const std::string key = lower(trim(line.substr(1, colon - 1)));
    return std::any_of(std::begin(kKeys), std::end(kKeys), [&](const char* k) { return key == k; });
}

std::vector<std::string> splitLines(std::string text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);  // UTF-8 byte-order mark
    }
    std::vector<std::string> lines;
    std::string current;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            lines.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    lines.push_back(current);
    return lines;
}

} // namespace

std::optional<Lyrics> parseLyrics(const std::string& text) {
    const std::vector<std::string> rawLines = splitLines(text);

    Lyrics synced;
    synced.synced = true;
    double offsetSeconds = 0.0;

    for (const std::string& raw : rawLines) {
        std::string line = trim(raw);
        std::vector<double> stamps;

        // Leading [..] groups: timestamps, or metadata tags.
        while (!line.empty() && line.front() == '[') {
            const std::size_t close = line.find(']');
            if (close == std::string::npos) {
                break;
            }
            const std::string inside = line.substr(1, close - 1);
            if (const auto stamp = parseTimestamp(inside)) {
                stamps.push_back(*stamp);
            } else {
                const std::size_t colon = inside.find(':');
                if (colon != std::string::npos && lower(trim(inside.substr(0, colon))) == "offset") {
                    try {
                        offsetSeconds = std::stod(trim(inside.substr(colon + 1))) / 1000.0;
                    } catch (const std::exception&) {
                        // a malformed offset is ignored
                    }
                }
                // any other [tag:value] is metadata; skip it
            }
            line = trim(line.substr(close + 1));
        }

        if (stamps.empty()) {
            continue;  // metadata, blank, or a line with no time: not part of a synced file
        }
        const std::string content = stripWordStamps(line);
        for (double stamp : stamps) {
            synced.lines.push_back({std::max(0.0, stamp - offsetSeconds), content});
        }
    }

    if (!synced.lines.empty()) {
        std::stable_sort(synced.lines.begin(), synced.lines.end(),
                         [](const LyricLine& a, const LyricLine& b) { return a.timeSeconds < b.timeSeconds; });
        return synced;
    }

    // No timestamps anywhere: treat it as plain text, one entry per line.
    Lyrics plain;
    plain.synced = false;
    bool anyText = false;
    for (const std::string& raw : rawLines) {
        const std::string line = trim(raw);
        if (isLrcMetadataLine(line)) {
            continue;
        }
        anyText = anyText || !line.empty();
        plain.lines.push_back({-1.0, line});
    }
    if (!anyText) {
        return std::nullopt;
    }
    // Trim blank lines from both ends, keep the ones in the middle (stanza breaks).
    while (!plain.lines.empty() && plain.lines.front().text.empty()) {
        plain.lines.erase(plain.lines.begin());
    }
    while (!plain.lines.empty() && plain.lines.back().text.empty()) {
        plain.lines.pop_back();
    }
    return plain;
}

std::optional<Lyrics> loadLyricsForTrack(const std::string& audioPath, const std::string& embeddedLyrics) {
    namespace fs = std::filesystem;
    if (!audioPath.empty()) {
        fs::path sidecar = pathFromUtf8(audioPath);  // engine strings are UTF-8 (PathUtil.hpp)
        sidecar.replace_extension(".lrc");
        std::error_code ec;
        if (fs::is_regular_file(sidecar, ec)) {
            std::ifstream file(sidecar, std::ios::binary);
            if (file) {
                const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                if (auto parsed = parseLyrics(content)) {
                    return parsed;
                }
            }
        }
    }
    if (!embeddedLyrics.empty()) {
        return parseLyrics(embeddedLyrics);
    }
    return std::nullopt;
}

int currentLyricIndex(const Lyrics& lyrics, double positionSeconds) {
    if (!lyrics.synced || lyrics.lines.empty()) {
        return -1;
    }
    // First line strictly after the position; the one before it is current.
    const auto after = std::upper_bound(lyrics.lines.begin(), lyrics.lines.end(), positionSeconds,
                                        [](double position, const LyricLine& line) { return position < line.timeSeconds; });
    return static_cast<int>(std::distance(lyrics.lines.begin(), after)) - 1;
}

} // namespace lyric::core
