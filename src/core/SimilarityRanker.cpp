#include "Lyric/core/SimilarityRanker.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <random>

namespace lyric::core {

namespace {

std::string key(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

double tempoDistance(double a, double b) {
    // 120 against 60 or 240 is the same groove; compare after allowing for half / double time.
    double best = 1e9;
    for (const double factor : {1.0, 2.0, 0.5}) best = std::min(best, std::abs(a * factor - b) / b);
    return best;
}

bool keysClose(const TrackFeatures& a, const TrackFeatures& b) {
    if (a.keyIndex < 0 || b.keyIndex < 0) return false;
    if (a.keyIndex == b.keyIndex) return true;
    const int fifths = ((a.keyIndex - b.keyIndex) * 7) % 12;  // distance along the circle of fifths
    const int d = std::min((fifths + 12) % 12, (12 - (fifths + 12) % 12) % 12);
    return d <= 1;
}

}  // namespace

double similarityScore(const TrackFeatures& a, const TrackFeatures& b) {
    double score = 0.0;
    // Artist identity is a small continuity bonus, never the dominant signal.
    // This keeps a radio seeded by one song from becoming an artist-only queue.
    if (!a.artist.empty() && key(a.artist) == key(b.artist)) score += 0.65;
    if (!a.genre.empty() && key(a.genre) == key(b.genre)) score += 2.0;
    if (a.bpm > 40.0 && b.bpm > 40.0) {
        const double d = tempoDistance(a.bpm, b.bpm);
        score += d <= 0.05 ? 1.5 : (d <= 0.10 ? 0.8 : 0.0);
    }
    if (a.energy >= 0.0 && b.energy >= 0.0) {
        const double d = std::abs(a.energy - b.energy);
        score += d < 0.15 ? 1.2 : (d < 0.30 ? 0.5 : 0.0);
    }
    if (keysClose(a, b)) score += a.minor == b.minor ? 0.8 : 0.4;
    if (a.year > 0 && b.year > 0 && std::abs(a.year - b.year) <= 3) score += 0.4;
    return score;
}

std::vector<std::string> pickSimilar(const TrackFeatures& seed, const std::vector<TrackFeatures>& pool, const SimilarityOptions& options) {
    std::mt19937_64 rng(options.seed);
    std::uniform_real_distribution<double> jitter(0.0, 0.9);  // enough to reorder near-equal songs, not whole tiers
    struct Entry { double score; const TrackFeatures* track; };
    std::vector<Entry> entries;
    entries.reserve(pool.size());
    for (const TrackFeatures& t : pool) {
        if (t.id.empty() || t.id == seed.id) continue;
        entries.push_back({similarityScore(seed, t) + jitter(rng), &t});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& x, const Entry& y) { return x.score > y.score; });

    std::vector<std::string> out;
    std::map<std::string, int> perArtist;
    const int cap = std::max(1, options.maxPerArtist);
    for (const Entry& e : entries) {
        if (out.size() >= options.count) break;
        const std::string artist = key(e.track->artist);
        if (!artist.empty() && perArtist[artist] >= cap) continue;
        ++perArtist[artist];
        out.push_back(e.track->id);
    }
    // Too few after the artist cap (a tiny library): fill up with what is left, best first.
    for (const Entry& e : entries) {
        if (out.size() >= options.count) break;
        if (std::find(out.begin(), out.end(), e.track->id) == out.end()) out.push_back(e.track->id);
    }
    return out;
}

} // namespace lyric::core
