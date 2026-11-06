#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lyric::core {

/// What is known about a song (any field may be missing: 0 / empty / negative).
struct TrackFeatures {
    std::string id;
    std::string title;
    std::string artist;
    std::string genre;       ///< canonical genre name
    double bpm = 0.0;
    double energy = -1.0;    ///< 0..1
    int year = 0;
    int keyIndex = -1;       ///< 0..11 (C = 0), -1 unknown
    bool minor = false;
};

struct SimilarityOptions {
    std::size_t count = 20;
    std::uint64_t seed = 1;   ///< a different seed gives a different (but still similar) playlist
    int maxPerArtist = 2;     ///< keeps a playlist varied while allowing a little continuity from the seed artist
};

/// How alike two songs are (higher = more alike). Same artist, same genre, matching tempo (also at half or
/// double speed), close energy, compatible key and nearby years all add up.
double similarityScore(const TrackFeatures& a, const TrackFeatures& b);

/// Picks songs from `pool` that go with `seed`, best matches first with a little shuffling among close
/// scores so that asking again gives a fresh playlist. The seed itself is never included.
std::vector<std::string> pickSimilar(const TrackFeatures& seed, const std::vector<TrackFeatures>& pool, const SimilarityOptions& options = {});

} // namespace lyric::core
