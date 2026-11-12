#include "Lyric/core/TrackFeatureSet.hpp"

#include "Lyric/core/MoodClassifier.hpp"
#include "Lyric/core/RecordingIdentity.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lyric::core {

namespace {

double jaccard(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    if (a.empty() || b.empty()) return 0.0;
    std::set<std::string> sa(a.begin(), a.end()), sb(b.begin(), b.end());
    std::size_t inter = 0;
    for (const std::string& x : sa) inter += sb.count(x);
    return static_cast<double>(inter) / static_cast<double>(sa.size() + sb.size() - inter);
}

bool intersects(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    for (const std::string& x : a) {
        if (std::find(b.begin(), b.end(), x) != b.end()) return true;
    }
    return false;
}

// Moods that sit next to each other.
int moodGroup(const std::string& mood) {
    if (mood == "Energetic" || mood == "Intense") return 0;
    if (mood == "Upbeat") return 1;
    if (mood == "Chill" || mood == "Mellow") return 2;
    if (mood == "Melancholic") return 3;
    return -1;
}

double moodSimilarity(const std::string& a, const std::string& b) {
    if (a == b) return 1.0;
    const int ga = moodGroup(a), gb = moodGroup(b);
    if (ga < 0 || gb < 0) return 0.5;
    if (ga == gb) return 0.8;
    if ((ga == 0 && gb == 1) || (ga == 1 && gb == 0)) return 0.55;
    if ((ga == 2 && gb == 3) || (ga == 3 && gb == 2)) return 0.55;
    return 0.1;
}

// Closeness of two keys around the circle of fifths (same key or its relative = 1).
double keySimilarity(int ka, bool minorA, int kb, bool minorB) {
    auto fifths = [](int key) { return (key * 7) % 12; };
    int fa = fifths(ka), fb = fifths(kb);
    if (minorA != minorB) {            // relative major / minor: the minor sits three semitones below
        if (minorA) fa = fifths((ka + 3) % 12); else fb = fifths((kb + 3) % 12);
    }
    int d = std::abs(fa - fb);
    d = std::min(d, 12 - d);
    return 1.0 - std::min(1.0, d / 4.0);
}

double tempoSimilarity(double a, double b, double tolerance) {
    if (a <= 0.0 || b <= 0.0) return 0.0;
    const double direct = std::abs(a - b);
    const double halfTime = std::abs(a - b * 2.0) / 2.0;   // 70 vs 140 counts as close, though a little less than the same speed
    const double doubleTime = std::abs(a * 2.0 - b) / 2.0;
    const double best = std::min({direct, halfTime * 1.3, doubleTime * 1.3});
    return 1.0 - std::min(1.0, best / tolerance);
}

} // namespace

double sourceTrust(const std::string& provenance) {
    if (provenance == "tags") return 0.9;
    if (provenance == "analysis") return 0.85;
    if (provenance == "provider") return 0.7;
    if (provenance == "inferred") return 0.4;
    return 0.0;
}

double featureConfidence(const TrackFeatureSet& f) {
    // Which of the facts that make two songs comparable are known, each weighted by how far its source is trusted.
    struct Fact { bool known; const char* group; double weight; };
    const Fact facts[] = {
        {!f.genres.empty(), "genre", 2.0}, {!f.artists.empty(), "artist", 2.0}, {f.bpm.has_value(), "bpm", 1.5},
        {f.energy.has_value(), "energy", 1.5}, {!f.mood.empty(), "mood", 1.5}, {f.keyIndex.has_value(), "key", 0.5},
        {f.releaseYear > 0, "year", 0.5}, {f.valence.has_value(), "valence", 0.5}};
    double total = 0.0, known = 0.0;
    for (const Fact& fact : facts) {
        total += fact.weight;
        if (!fact.known) continue;
        const auto it = f.provenance.find(fact.group);
        known += fact.weight * (it == f.provenance.end() ? 0.6 : sourceTrust(it->second));
    }
    return total <= 0.0 ? 0.0 : std::clamp(known / total, 0.0, 1.0);
}

TrackFeatureSet featuresFromLocal(const TrackFeatures& local) {
    TrackFeatureSet f;
    const IdentityInput in{local.title, local.artist, "", "", 0};
    f.canonicalTrackId = makeIdentity(in).canonicalId;
    if (!local.genre.empty()) { f.genres.push_back(canonicalGenre(local.genre)); f.provenance["genre"] = "tags"; }
    const std::string artist = normalizeText(local.artist);
    if (!artist.empty()) { f.artists.push_back(artist); f.provenance["artist"] = "tags"; }
    if (local.bpm > 0.0) { f.bpm = local.bpm; f.provenance["bpm"] = "analysis"; }
    if (local.energy >= 0.0) { f.energy = std::clamp(local.energy, 0.0, 1.0); f.provenance["energy"] = "analysis"; }
    if (local.year > 0) { f.releaseYear = local.year; f.provenance["year"] = "tags"; }
    if (local.keyIndex >= 0) { f.keyIndex = local.keyIndex; f.minor = local.minor; f.provenance["key"] = "analysis"; }
    MoodInput mi;
    mi.bpm = local.bpm;
    mi.energy = local.energy;
    if (local.keyIndex >= 0) mi.minorKey = local.minor;
    const Mood mood = classifyMood(mi);
    if (mood != Mood::Unknown) { f.mood = moodName(mood); f.provenance["mood"] = "analysis"; }
    f.confidence = featureConfidence(f);
    return f;
}

TrackFeatureSet featuresFromOnline(const std::string& title, const std::string& artist, const std::string& genreHint,
                                   std::int64_t durationMs, int year) {
    TrackFeatureSet f;
    const ParsedTrack parsed = parseTrack(title, artist);
    f.canonicalTrackId = makeIdentity({title, artist, "", "", durationMs}).canonicalId;
    if (!parsed.primaryArtist.empty()) {
        f.artists.push_back(parsed.primaryArtist);
        for (const std::string& a : parsed.featuredArtists) f.artists.push_back(a);
        f.provenance["artist"] = "provider";
    }
    std::string genre = canonicalGenre(genreHint);
    if (genre.empty()) genre = findGenreIn(title);
    if (!genre.empty()) { f.genres.push_back(genre); f.provenance["genre"] = genreHint.empty() ? "inferred" : "inferred"; }
    f.durationMs = durationMs;
    if (year > 0) { f.releaseYear = year; f.provenance["year"] = "provider"; }
    f.confidence = featureConfidence(f);
    return f;
}

TrackFeatureSet mergeFeatures(TrackFeatureSet base, const TrackFeatureSet& extra) {
    auto better = [&](const char* group) {
        const auto b = base.provenance.find(group);
        const auto e = extra.provenance.find(group);
        const double bt = b == base.provenance.end() ? -1.0 : sourceTrust(b->second);
        const double et = e == extra.provenance.end() ? -1.0 : sourceTrust(e->second);
        return et > bt;
    };
    auto take = [&](const char* group) {
        const auto e = extra.provenance.find(group);
        if (e != extra.provenance.end()) base.provenance[group] = e->second;
    };
    if (base.canonicalTrackId.empty()) base.canonicalTrackId = extra.canonicalTrackId;
    if ((base.genres.empty() || better("genre")) && !extra.genres.empty()) { base.genres = extra.genres; take("genre"); }
    if (base.subgenres.empty()) base.subgenres = extra.subgenres;
    if ((base.artists.empty() || better("artist")) && !extra.artists.empty()) { base.artists = extra.artists; take("artist"); }
    if (base.relatedArtists.empty()) base.relatedArtists = extra.relatedArtists;
    if ((!base.bpm || better("bpm")) && extra.bpm) { base.bpm = extra.bpm; take("bpm"); }
    if ((!base.energy || better("energy")) && extra.energy) { base.energy = extra.energy; take("energy"); }
    if ((!base.mood.size() || better("mood")) && !extra.mood.empty()) { base.mood = extra.mood; take("mood"); }
    if (!base.valence) base.valence = extra.valence;
    if (!base.danceability) base.danceability = extra.danceability;
    if (!base.acousticness) base.acousticness = extra.acousticness;
    if (!base.instrumentalness) base.instrumentalness = extra.instrumentalness;
    if (!base.speechiness) base.speechiness = extra.speechiness;
    if ((!base.keyIndex || better("key")) && extra.keyIndex) { base.keyIndex = extra.keyIndex; base.minor = extra.minor; take("key"); }
    if (base.releaseYear == 0 && extra.releaseYear > 0) { base.releaseYear = extra.releaseYear; take("year"); }
    if (base.durationMs == 0) base.durationMs = extra.durationMs;
    for (const std::string& t : extra.moodTags) if (std::find(base.moodTags.begin(), base.moodTags.end(), t) == base.moodTags.end()) base.moodTags.push_back(t);
    base.confidence = featureConfidence(base);
    return base;
}

SimilarityEvidence compareFeatures(const TrackFeatureSet& a, const TrackFeatureSet& b, const PulseConfig& config) {
    SimilarityEvidence out;
    double weighted = 0.0, weights = 0.0, possible = 0.0;
    auto trust = [&](const TrackFeatureSet& f, const char* group) {
        const auto it = f.provenance.find(group);
        return it == f.provenance.end() ? 0.6 : sourceTrust(it->second);
    };
    auto add = [&](double weight, double confidence, double similarity) {
        possible += weight;
        weighted += weight * confidence * similarity;
        weights += weight * confidence;
    };

    // Genres (and subgenres), the artist link, tempo, energy, mood, key, year, and the finer audio traits.
    possible += 0.0;
    if (!a.genres.empty() && !b.genres.empty()) {
        const double s = jaccard(a.genres, b.genres);
        add(3.0, std::min(trust(a, "genre"), trust(b, "genre")), s);
        if (s >= 0.5) out.reasons.push_back("similar_genre");
    } else {
        possible += 3.0;
    }
    if (!a.subgenres.empty() && !b.subgenres.empty()) add(2.0, 0.7, jaccard(a.subgenres, b.subgenres));
    if (!a.artists.empty() && !b.artists.empty()) {
        if (intersects(a.artists, b.artists)) {
            add(3.0, 0.9, 1.0);
            out.reasons.push_back("same_artist");
        } else if (intersects(a.relatedArtists, b.artists) || intersects(b.relatedArtists, a.artists)) {
            add(3.0, 0.7, 0.8);
            out.reasons.push_back("related_artist");
        } else {
            possible += 0.0;   // two different artists with no known link say nothing either way
        }
    }
    if (a.bpm && b.bpm) {
        const double s = tempoSimilarity(*a.bpm, *b.bpm, config.bpmTolerance);
        add(2.0, std::min(trust(a, "bpm"), trust(b, "bpm")), s);
        if (s >= 0.7) out.reasons.push_back("similar_tempo");
    } else possible += 2.0;
    if (a.energy && b.energy) {
        const double s = 1.0 - std::min(1.0, std::abs(*a.energy - *b.energy) * 1.5);
        add(2.0, std::min(trust(a, "energy"), trust(b, "energy")), s);
        if (s >= 0.7) out.reasons.push_back("similar_energy");
    } else possible += 2.0;
    if (!a.mood.empty() && !b.mood.empty()) {
        const double s = moodSimilarity(a.mood, b.mood);
        add(2.0, std::min(trust(a, "mood"), trust(b, "mood")), s);
        if (s >= 0.8) out.reasons.push_back("similar_mood");
    } else possible += 2.0;
    if (a.valence && b.valence) add(1.5, 0.7, 1.0 - std::min(1.0, std::abs(*a.valence - *b.valence)));
    if (a.danceability && b.danceability) add(1.0, 0.7, 1.0 - std::min(1.0, std::abs(*a.danceability - *b.danceability)));
    if (a.acousticness && b.acousticness) add(1.0, 0.7, 1.0 - std::min(1.0, std::abs(*a.acousticness - *b.acousticness)));
    if (a.instrumentalness && b.instrumentalness) add(0.5, 0.7, 1.0 - std::min(1.0, std::abs(*a.instrumentalness - *b.instrumentalness)));
    if (a.speechiness && b.speechiness) add(0.5, 0.7, 1.0 - std::min(1.0, std::abs(*a.speechiness - *b.speechiness)));
    if (a.keyIndex && b.keyIndex && a.minor && b.minor) add(0.5, 0.8, keySimilarity(*a.keyIndex, *a.minor, *b.keyIndex, *b.minor));
    else possible += 0.5;
    if (a.releaseYear > 0 && b.releaseYear > 0) add(0.5, 0.8, 1.0 - std::min(1.0, std::abs(a.releaseYear - b.releaseYear) / 20.0));
    else possible += 0.5;

    if (weights <= 0.0) { out.score = 0.5; out.confidence = 0.0; return out; }
    out.score = std::clamp(weighted / weights, 0.0, 1.0);
    out.confidence = std::clamp(weights / std::max(possible, 1e-9), 0.0, 1.0);
    return out;
}

} // namespace lyric::core
