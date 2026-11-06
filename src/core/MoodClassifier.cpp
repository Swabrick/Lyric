#include "Lyric/core/MoodClassifier.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace lyric::core {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string squash(std::string_view s) {  // letters and digits only: "Hip-Hop/Rap" -> "hiphoprap"
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

struct GenreRule {
    const char* canonical;
    std::array<const char*, 6> keys;  // squashed spellings; "" ends the list
};

const std::array<GenreRule, 27> kGenres{{
    {"Afrobeats", {"afrobeats", "afrobeat", "afropop", "afroswing", "amapiano", "naija"}},
    {"Hip-Hop", {"hiphop", "rap", "hiphoprap", "trap", "drill", "boombap"}},
    {"R&B", {"rnb", "randb", "rhythmandblues", "contemporaryrnb", "neosoul", ""}},
    {"Pop", {"pop", "popmusic", "kpop", "synthpop", "dancepop", "indiepop"}},
    {"Rock", {"rock", "hardrock", "classicrock", "altrock", "indierock", "punk"}},
    {"Metal", {"metal", "heavymetal", "deathmetal", "metalcore", "", ""}},
    {"Electronic", {"electronic", "edm", "electronica", "synthwave", "dubstep", "techno"}},
    {"House", {"house", "deephouse", "techhouse", "afrohouse", "", ""}},
    {"Dance", {"dance", "disco", "eurodance", "", "", ""}},
    {"Jazz", {"jazz", "smoothjazz", "bebop", "jazzfusion", "", ""}},
    {"Blues", {"blues", "bluesrock", "", "", "", ""}},
    {"Soul", {"soul", "motown", "funk", "gospelsoul", "", ""}},
    {"Gospel", {"gospel", "worship", "praise", "christian", "", ""}},
    {"Reggae", {"reggae", "dancehall", "dub", "ska", "", ""}},
    {"Country", {"country", "bluegrass", "americana", "folkcountry", "", ""}},
    {"Folk", {"folk", "singersongwriter", "acoustic", "", "", ""}},
    {"Classical", {"classical", "orchestral", "piano", "baroque", "opera", ""}},
    {"Latin", {"latin", "reggaeton", "salsa", "bachata", "latinpop", ""}},
    {"Lo-fi", {"lofi", "lofihiphop", "chillhop", "", "", ""}},
    {"Chill", {"chill", "chillout", "relax", "downtempo", "ambient", ""}},
    {"Indie", {"indie", "indiefolk", "alternative", "dreampop", "", ""}},
    {"Benga", {"benga", "genge", "gengetone", "kenyan", "bongoflava", ""}},
    {"Soundtrack", {"soundtrack", "score", "ost", "film", "", ""}},
    {"Blues Rock", {"bluesrock", "", "", "", "", ""}},
    {"Techno", {"techno", "minimaltechno", "", "", "", ""}},
    {"K-Pop", {"kpop", "", "", "", "", ""}},
    {"Workout", {"workout", "gym", "running", "", "", ""}},
}};

}  // namespace

Mood classifyMood(const MoodInput& in) {
    double energy = in.energy;
    if (energy > 1.5) energy /= 10.0;
    const bool haveEnergy = energy >= 0.0;
    const bool haveBpm = in.bpm > 40.0;
    if (!haveEnergy && !haveBpm) return Mood::Unknown;
    if (!haveEnergy) energy = std::clamp((in.bpm - 70.0) / 90.0, 0.0, 1.0);  // tempo alone: a rough guess
    const bool minor = in.minorKey.value_or(false);
    const double bpm = haveBpm ? in.bpm : 100.0;

    if (energy >= 0.72) {
        if (minor && bpm < 110.0) return Mood::Intense;
        return bpm >= 112.0 ? Mood::Energetic : Mood::Upbeat;
    }
    if (energy >= 0.52) {
        if (minor) return Mood::Intense;
        return bpm >= 100.0 ? Mood::Upbeat : Mood::Mellow;
    }
    if (energy >= 0.32) return minor ? Mood::Melancholic : Mood::Mellow;
    return minor ? Mood::Melancholic : Mood::Chill;
}

const char* moodName(Mood mood) {
    switch (mood) {
        case Mood::Energetic: return "Energetic";
        case Mood::Upbeat: return "Upbeat";
        case Mood::Intense: return "Intense";
        case Mood::Chill: return "Chill";
        case Mood::Mellow: return "Mellow";
        case Mood::Melancholic: return "Melancholic";
        case Mood::Unknown: break;
    }
    return "";
}

namespace {
const char* exactGenre(const std::string& key) {
    // The first rule that lists the spelling wins, so "Blues Rock" never hides "Rock".
    for (const GenreRule& rule : kGenres) {
        for (const char* spelling : rule.keys) {
            if (spelling[0] != '\0' && key == spelling) return rule.canonical;
        }
    }
    return nullptr;
}
}  // namespace

std::string canonicalGenre(std::string_view raw) {
    const std::string key = squash(raw);
    if (key.empty()) return {};
    if (const char* exact = exactGenre(key)) return exact;
    // A tag such as "Hip-Hop/Rap; Pop": the first part that is a known spelling.
    std::string part;
    for (char c : std::string(raw) + ";") {
        if (c == ';' || c == '/' || c == ',') {
            const std::string k = squash(part);
            if (!k.empty() && k != key) {
                if (const char* exact = exactGenre(k)) return exact;
            }
            part.clear();
        } else {
            part.push_back(c);
        }
    }
    // Unknown: tidy the text (first letter of every word capital).
    std::string out;
    bool start = true;
    for (unsigned char c : lower(raw)) {
        if (std::isspace(c)) {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            start = true;
        } else {
            out.push_back(static_cast<char>(start ? std::toupper(c) : c));
            start = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string findGenreIn(std::string_view text) {
    const std::string haystack = lower(text);
    // Whole words only, longest spelling first, so "rap" is not found inside "trapeze".
    struct Hit { std::size_t length; const char* canonical; };
    Hit best{0, nullptr};
    auto isWordChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    for (const GenreRule& rule : kGenres) {
        for (const char* spelling : rule.keys) {
            if (spelling[0] == '\0') continue;
            // search the squashed spelling as a word in the lower-cased text with separators removed between letters of the word
            std::string needle = spelling;
            std::size_t from = 0;
            while ((from = haystack.find(needle, from)) != std::string::npos) {
                const bool leftOk = from == 0 || !isWordChar(haystack[from - 1]);
                const std::size_t end = from + needle.size();
                const bool rightOk = end >= haystack.size() || !isWordChar(haystack[end]) || (haystack[end] == 's' && (end + 1 >= haystack.size() || !isWordChar(haystack[end + 1])));
                if (leftOk && rightOk && needle.size() > best.length) best = {needle.size(), rule.canonical};
                from = end;
            }
        }
    }
    // Spelled with a space or a dash: "hip hop", "r&b", "lo-fi", "k-pop".
    for (const auto& [spelled, canonical] : std::array<std::pair<const char*, const char*>, 6>{{{"hip hop", "Hip-Hop"}, {"hip-hop", "Hip-Hop"}, {"r&b", "R&B"}, {"lo-fi", "Lo-fi"}, {"lo fi", "Lo-fi"}, {"k-pop", "K-Pop"}}}) {
        const std::size_t at = haystack.find(spelled);
        if (at != std::string::npos && std::string_view(spelled).size() > best.length) best = {std::string_view(spelled).size(), canonical};
    }
    return best.canonical ? best.canonical : "";
}

const std::string* knownGenres(std::size_t* count) {
    static const std::array<std::string, 22> names{{
        "Afrobeats", "Hip-Hop", "R&B", "Pop", "Rock", "Electronic", "House", "Dance", "Jazz", "Soul", "Gospel", "Reggae",
        "Country", "Folk", "Classical", "Latin", "Lo-fi", "Chill", "Indie", "Amapiano", "Blues", "Metal"}};
    if (count) *count = names.size();
    return names.data();
}

} // namespace lyric::core
