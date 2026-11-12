#include "Lyric/core/RecordingIdentity.hpp"

#include "Lyric/core/Sha256.hpp"
#include "Lyric/core/TextFold.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace lyric::core {

namespace {

bool isAsciiAlnum(unsigned char c) { return std::isalnum(c) != 0; }

std::vector<std::string> splitWords(const std::string& folded) {
    std::vector<std::string> words;
    std::istringstream in(folded);
    std::string w;
    while (in >> w) words.push_back(w);
    return words;
}

std::string join(const std::vector<std::string>& words, const char* sep = " ") {
    std::string out;
    for (const std::string& w : words) {
        if (!out.empty()) out += sep;
        out += w;
    }
    return out;
}

std::string hashHex(const std::string& text, std::size_t chars) {
    Sha256 h;
    h.update(text.data(), text.size());
    return h.finalizeHex().substr(0, chars);
}

// Words that only decorate an upload (they say nothing about which recording it is).
const std::set<std::string>& decorationWords() {
    static const std::set<std::string> words{
        "official", "audio", "video", "music", "lyrics", "lyric", "visualizer", "visualiser", "visualization", "hd", "hq",
        "4k", "uhd", "1080p", "720p", "topic", "vevo", "explicit", "clean", "full", "mv", "new", "out", "now", "song",
        "single", "deluxe", "bonus", "track", "album", "provided", "youtube", "by", "with", "on", "screen", "version",
        "performance", "the", "a", "an", "and"};
    return words;
}

bool isDecorationOnly(const std::string& folded) {
    const auto words = splitWords(folded);
    if (words.empty()) return true;
    // "original mix" / "original version" decorate; "album version" too.
    if (folded == "original mix" || folded == "original version" || folded == "album version" || folded == "original") return true;
    for (const std::string& w : words) {
        if (!decorationWords().count(w)) return false;
    }
    return true;
}

// Version-defining phrases, in the form they are folded to.
struct VersionWord { const char* phrase; const char* label; };
const VersionWord kVersionWords[] = {
    {"live", "live"}, {"acoustic", "acoustic"}, {"remix", "remix"}, {"sped up", "sped up"}, {"speed up", "sped up"},
    {"speedup", "sped up"}, {"slowed", "slowed"}, {"reverb", "reverb"}, {"instrumental", "instrumental"},
    {"remastered", "remastered"}, {"remaster", "remastered"}, {"radio edit", "radio edit"}, {"extended", "extended"},
    {"demo", "demo"}, {"cover", "cover"}, {"karaoke", "karaoke"}, {"nightcore", "nightcore"}, {"8d", "8d"},
    {"bass boosted", "bass boosted"}, {"reprise", "reprise"}, {"stripped", "stripped"}, {"unplugged", "unplugged"},
    {"mashup", "mashup"}, {"a cappella", "a cappella"}, {"acapella", "a cappella"}, {"edit", "edit"},
    {"single version", "single version"}, {"club mix", "club mix"}, {"dub", "dub"}, {"rework", "rework"},
    {"flip", "flip"}, {"vip", "vip"}, {"piano version", "piano version"}, {"slowed and reverb", "slowed reverb"}};

bool containsPhrase(const std::string& folded, const std::string& phrase) {
    const std::string padded = " " + folded + " ";
    return padded.find(" " + phrase + " ") != std::string::npos;
}

// The label of a segment such as "Live at Wembley 2019", "Drake Remix", "2011 Remaster"; "" when it is not a version.
std::string versionLabelOf(const std::string& folded) {
    bool any = false;
    std::string text = folded;
    for (const VersionWord& vw : kVersionWords) {
        if (containsPhrase(folded, vw.phrase)) { any = true; break; }
    }
    // "<name>s version" (Taylor's Version): the name decides which recording it is.
    if (!any && containsPhrase(folded, "version") && !isDecorationOnly(folded)) any = true;
    if (!any) return {};

    // Rewrite synonyms, drop decoration words and years of a remaster.
    const bool remaster = containsPhrase(folded, "remaster") || containsPhrase(folded, "remastered");
    std::vector<std::string> out;
    for (std::string w : splitWords(text)) {
        if (w == "remaster") w = "remastered";
        if (w == "speed" ) w = "sped";
        if (w == "speedup") w = "sped up";
        if (w == "acapella") w = "a cappella";
        if (remaster && !w.empty() && std::all_of(w.begin(), w.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) continue;
        if (decorationWords().count(w) && w != "version" && w != "live") continue;
        out.push_back(w);
    }
    // "sped up version" -> "sped up"; keep "version" only with a qualifier ("taylors version").
    if (out.size() > 1 && out.back() == "version") {
        const std::string head = join(std::vector<std::string>(out.begin(), out.end() - 1));
        bool known = false;
        for (const VersionWord& vw : kVersionWords) if (containsPhrase(head, vw.phrase)) known = true;
        if (known) out.pop_back();
    }
    if (out.size() == 1 && out[0] == "version") return {};
    return join(out);
}

// Splits "A, B & C", "A x B", "A feat. B" into names (raw text, trimmed).
std::vector<std::string> splitNames(std::string_view raw) {
    std::string text(raw);
    std::vector<std::string> names;
    std::string current;
    auto flush = [&] {
        const std::string n = normalizeText(current);
        if (!n.empty()) names.push_back(n);
        current.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == ',' || c == '&' || c == '/' || c == ';' || c == '+') { flush(); continue; }
        // " x " and " and " as separators
        if (c == ' ' && i + 3 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X') && text[i + 2] == ' ') { flush(); i += 2; continue; }
        if (c == ' ' && i + 5 <= text.size() && text.compare(i, 5, " and ") == 0) { flush(); i += 4; continue; }
        current += c;
    }
    flush();
    return names;
}

std::string trimmed(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

struct Pieces {
    std::string main;                   // text outside brackets
    std::vector<std::string> brackets;  // text inside (...) [...] {...}
};

Pieces splitBrackets(const std::string& text) {
    Pieces p;
    int depth = 0;
    char open = 0;
    std::string current;
    for (char c : text) {
        if (depth == 0 && (c == '(' || c == '[' || c == '{')) { depth = 1; open = c; current.clear(); continue; }
        if (depth > 0) {
            if (c == open) ++depth;
            const char close = open == '(' ? ')' : (open == '[' ? ']' : '}');
            if (c == close && --depth == 0) { p.brackets.push_back(current); p.main += ' '; continue; }
            current += c;
            continue;
        }
        p.main += c;
    }
    if (depth > 0) p.main += " " + current;  // an unclosed bracket: keep its text
    return p;
}

// Replaces typographic separators by plain ones so "Artist – Song" splits like "Artist - Song".
std::string plainDashes(std::string s) {
    for (const char* dash : {"\xE2\x80\x93", "\xE2\x80\x94", "\xE2\x88\x92"}) {
        std::size_t pos;
        while ((pos = s.find(dash)) != std::string::npos) s.replace(pos, 3, "-");
    }
    return s;
}

} // namespace

std::string normalizeText(std::string_view utf8) {
    std::string folded = foldForSearch(std::string(utf8));
    // Apostrophes vanish ("don't" -> "dont"), "&" is "and", other punctuation separates words.
    std::string out;
    out.reserve(folded.size());
    for (std::size_t i = 0; i < folded.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(folded[i]);
        if (c == '\'' ) continue;
        if (c == 0xE2 && i + 2 < folded.size() && static_cast<unsigned char>(folded[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(folded[i + 2]) == 0x99 || static_cast<unsigned char>(folded[i + 2]) == 0x98)) { i += 2; continue; }
        if (c == '&') { out += " and "; continue; }
        if (c >= 0x80 || isAsciiAlnum(c)) {
            // Typographic punctuation (E2 80 xx) separates words; other multi-byte characters are letters.
            if (c == 0xE2 && i + 2 < folded.size() && static_cast<unsigned char>(folded[i + 1]) == 0x80) { out += ' '; i += 2; continue; }
            out += static_cast<char>(c);
        } else {
            out += ' ';
        }
    }
    std::string collapsed;
    bool space = true;
    for (char c : out) {
        if (c == ' ') { if (!space) collapsed += ' '; space = true; }
        else { collapsed += c; space = false; }
    }
    if (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    return collapsed;
}

ParsedTrack parseTrack(std::string_view titleView, std::string_view artistView) {
    ParsedTrack parsed;

    // ---- the artist (channel) ----
    std::string artistRaw = trimmed(std::string(artistView));
    {
        const std::string folded = normalizeText(artistRaw);
        if (folded.size() > 6 && folded.compare(folded.size() - 6, 6, " topic") == 0) parsed.channelWasTopic = true;
    }
    std::vector<std::string> artistNames = splitNames(artistRaw);
    for (std::string& n : artistNames) {
        if (n.size() > 6 && n.compare(n.size() - 6, 6, " topic") == 0) n.erase(n.size() - 6);
        if (n.size() > 4 && n.compare(n.size() - 4, 4, "vevo") == 0 && n.find(' ') == std::string::npos) n.erase(n.size() - 4);
        if (n.size() > 9 && n.compare(n.size() - 9, 9, " official") == 0) n.erase(n.size() - 9);
    }
    artistNames.erase(std::remove(artistNames.begin(), artistNames.end(), std::string()), artistNames.end());
    if (!artistNames.empty()) {
        parsed.primaryArtist = artistNames.front();
        for (std::size_t i = 1; i < artistNames.size(); ++i) parsed.featuredArtists.push_back(artistNames[i]);
    }

    // ---- the title ----
    std::string title = plainDashes(std::string(titleView));
    // "Song | Official Video": only the first part is the title; the others are decoration or version words.
    std::vector<std::string> trailing;
    {
        const std::size_t bar = title.find('|');
        if (bar != std::string::npos) {
            std::string rest = title.substr(bar + 1);
            title = title.substr(0, bar);
            std::size_t p;
            while ((p = rest.find('|')) != std::string::npos) {
                trailing.push_back(rest.substr(0, p));
                rest = rest.substr(p + 1);
            }
            trailing.push_back(rest);
        }
    }

    Pieces pieces = splitBrackets(title);
    std::vector<std::string> segments;     // bracket / dash-suffix / bar segments to classify (raw text)
    for (const std::string& b : pieces.brackets) segments.push_back(b);
    for (const std::string& t : trailing) segments.push_back(t);

    // Dash parts of the main text: "Artist - Song - Remastered 2011".
    std::vector<std::string> parts;
    {
        std::string current;
        const std::string& m = pieces.main;
        for (std::size_t i = 0; i < m.size(); ++i) {
            if (m[i] == '-' && i > 0 && i + 1 < m.size() && m[i - 1] == ' ' && m[i + 1] == ' ') {
                parts.push_back(current);
                current.clear();
                continue;
            }
            current += m[i];
        }
        parts.push_back(current);
    }
    for (std::string& p : parts) p = trimmed(p);
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const std::string& p) { return normalizeText(p).empty(); }), parts.end());

    std::size_t first = 0;
    if (parts.size() >= 2) {
        const std::string head = normalizeText(parts[0]);
        // "Artist - Song": the first part is the artist (it matches the channel, or the channel is unknown).
        bool headIsArtist = false;
        if (!parsed.primaryArtist.empty()) {
            const auto headNames = splitNames(parts[0]);
            headIsArtist = head == parsed.primaryArtist || (!headNames.empty() && headNames.front() == parsed.primaryArtist) ||
                           head.find(parsed.primaryArtist) == 0 || (head.size() > 3 && parsed.primaryArtist.find(head) == 0);
        } else if (splitWords(head).size() <= 4 && !versionLabelOf(head).size() && !isDecorationOnly(head)) {
            headIsArtist = true;
            const auto headNames = splitNames(parts[0]);
            if (!headNames.empty()) {
                parsed.primaryArtist = headNames.front();
                for (std::size_t i = 1; i < headNames.size(); ++i) parsed.featuredArtists.push_back(headNames[i]);
            }
        }
        if (headIsArtist) { first = 1; parsed.artistWasInTitle = true; }
    }
    std::string mainTitle = first < parts.size() ? parts[first] : std::string();
    for (std::size_t i = first + 1; i < parts.size(); ++i) segments.push_back(parts[i]);

    // "Song feat. X" / "Song ft X" without brackets.
    {
        const std::string folded = normalizeText(mainTitle);
        const auto words = splitWords(folded);
        for (std::size_t i = 1; i < words.size(); ++i) {
            if (words[i] == "feat" || words[i] == "ft" || words[i] == "featuring") {
                std::vector<std::string> left(words.begin(), words.begin() + static_cast<std::ptrdiff_t>(i));
                const std::string rest = join(std::vector<std::string>(words.begin() + static_cast<std::ptrdiff_t>(i) + 1, words.end()), " ");
                mainTitle = join(left);
                segments.push_back("feat " + rest);
                break;
            }
        }
    }

    // ---- classify the segments ----
    std::set<std::string> versions;
    std::string coreTitle = normalizeText(mainTitle);
    for (const std::string& raw : segments) {
        const std::string folded = normalizeText(raw);
        if (folded.empty()) continue;
        const auto words = splitWords(folded);
        // featured artists
        if (words[0] == "feat" || words[0] == "ft" || words[0] == "featuring" || words[0] == "with") {
            std::string rest = raw;
            const std::size_t sp = rest.find(' ');
            rest = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
            // "with" alone is decoration ("with lyrics"): only treat it as featuring when a name follows and no decoration words do
            const bool lyricsLike = words[0] == "with" && (isDecorationOnly(folded));
            if (!lyricsLike) {
                for (const std::string& n : splitNames(rest)) {
                    if (n != parsed.primaryArtist && std::find(parsed.featuredArtists.begin(), parsed.featuredArtists.end(), n) == parsed.featuredArtists.end())
                        parsed.featuredArtists.push_back(n);
                }
                continue;
            }
        }
        if (isDecorationOnly(folded)) continue;
        const std::string label = versionLabelOf(folded);
        if (!label.empty()) { versions.insert(label); continue; }
        // An unknown bracket ("Interlude", "Pt. 2") is part of the title.
        coreTitle += " " + folded;
    }
    parsed.coreTitle = normalizeText(coreTitle);
    {
        std::vector<std::string> sorted(versions.begin(), versions.end());
        parsed.versionLabel = join(sorted, "+");
    }
    std::sort(parsed.featuredArtists.begin(), parsed.featuredArtists.end());
    parsed.featuredArtists.erase(std::unique(parsed.featuredArtists.begin(), parsed.featuredArtists.end()), parsed.featuredArtists.end());
    return parsed;
}

std::int64_t parseDurationMs(std::string_view text) {
    std::string s = trimmed(std::string(text));
    if (s.empty()) return 0;
    std::vector<long long> fields;
    long long current = 0;
    bool digits = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') { current = current * 10 + (c - '0'); digits = true; }
        else if (c == ':') { if (!digits) return 0; fields.push_back(current); current = 0; digits = false; }
        else return 0;
    }
    if (!digits) return 0;
    fields.push_back(current);
    long long seconds = 0;
    for (long long f : fields) seconds = seconds * 60 + f;
    return seconds * 1000;
}

RecordingIdentity makeIdentity(const IdentityInput& input) {
    RecordingIdentity id;
    const ParsedTrack parsed = parseTrack(input.title, input.artist);
    id.normalizedTitle = parsed.coreTitle;
    id.normalizedArtist = parsed.primaryArtist;
    id.versionLabel = parsed.versionLabel;
    id.featuredArtists = parsed.featuredArtists;
    id.normalizedAlbum = normalizeText(input.album);
    id.isrc.clear();
    for (char c : input.isrc) if (std::isalnum(static_cast<unsigned char>(c))) id.isrc += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (id.isrc.size() != 12) id.isrc.clear();   // an ISRC is exactly 12 characters; anything else is not trustworthy
    id.durationMs = input.durationMs > 0 ? input.durationMs : 0;
    if (id.normalizedTitle.empty()) return id;    // nothing to identify

    id.canonicalId = "rec:" + hashHex(id.normalizedTitle + "\x1f" + id.normalizedArtist + "\x1f" + id.versionLabel, 16);
    id.workId = "work:" + hashHex(id.normalizedTitle, 12);

    double confidence = 0.35;
    if (!id.normalizedArtist.empty()) confidence += 0.25;
    if (id.durationMs > 0) confidence += 0.10;
    if (!id.normalizedAlbum.empty()) confidence += 0.05;
    if (!id.isrc.empty()) confidence += 0.25;
    if (parsed.artistWasInTitle || parsed.channelWasTopic) confidence += 0.10;
    const auto words = splitWords(id.normalizedTitle);
    if (words.size() == 1 && id.normalizedTitle.size() < 4) confidence -= 0.10;   // a very generic title
    if (id.normalizedArtist.empty()) confidence = std::min(confidence, 0.45);
    id.identityConfidence = std::clamp(confidence, 0.0, 1.0);
    return id;
}

} // namespace lyric::core
