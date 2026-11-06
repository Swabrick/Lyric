#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lyric::core {

/// How a song feels, worked out from what the analyzer measures (tempo, energy, major / minor).
enum class Mood { Unknown, Energetic, Upbeat, Intense, Chill, Mellow, Melancholic };

struct MoodInput {
    double bpm = 0.0;                ///< 0 = unknown
    double energy = -1.0;            ///< 0..1 (values above 1.5 are read as a 0..10 score); negative = unknown
    std::optional<bool> minorKey;    ///< unknown when empty
};

Mood classifyMood(const MoodInput& input);
const char* moodName(Mood mood);

/// Turns the many spellings of a genre ("hip hop", "Hip-Hop/Rap", "rnb", "afro beats") into one name
/// ("Hip-Hop", "R&B", "Afrobeats"). Unknown text comes back tidied up (trimmed, first letters capital);
/// empty text gives "".
std::string canonicalGenre(std::string_view raw);

/// Looks for a known genre inside free text (a playlist or shelf title, a song title) and returns its
/// canonical name, or "" when none is recognised.
std::string findGenreIn(std::string_view text);

/// The genres Lyric knows by name, for building mixes and for "something new".
const std::string* knownGenres(std::size_t* count);

} // namespace lyric::core
