#pragma once

#include "Lyric/core/ListeningEvent.hpp"
#include "Lyric/core/PulseConfig.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace lyric::core {

/// What the listener likes. Scores are signed affinities from -1 (clearly dislikes) to +1 (clearly likes); 0 is "no
/// opinion yet". Two kinds are derived from the same events: a long-term profile (stable taste, slow fade) and a
/// session profile (this sitting, fast fade), so the current mood steers the next songs without rewriting who
/// the listener is.
struct TasteProfile {
    std::vector<Scored> artists;            ///< best first
    std::vector<Scored> genres;
    std::vector<Scored> subgenres;
    std::vector<Scored> moods;
    std::vector<Scored> featurePreferences; ///< "energy:high", "tempo:fast" ... the shape of the music liked
    std::vector<Scored> dislikedArtists;
    std::vector<Scored> dislikedFeatures;
    std::set<std::string> heardArtists;     ///< every artist with any event (so "new artist" can be told from a known one)
    double discoveryOpenness = 0.5;         ///< 0..1: how well unfamiliar picks have gone
    double preferredEnergy = -1.0;          ///< -1 unknown
    double preferredBpm = 0.0;              ///< 0 unknown
    double profileConfidence = 0.0;         ///< 0..1: how much evidence there is at all
    std::int64_t updatedAt = 0;

    double artistAffinity(const std::string& foldedArtist) const;   ///< -1..1, 0 unknown
    double genreAffinity(const std::string& canonicalGenre) const;
    double moodAffinity(const std::string& mood) const;
    bool dislikes(const std::string& foldedArtist) const;
    bool knowsArtist(const std::string& foldedArtist) const { return heardArtists.count(foldedArtist) != 0; }
    bool empty() const { return heardArtists.empty() && genres.empty(); }
};

/// Derives a profile from events, each counted with eventValue() and faded by age (half as much every `halfLifeSeconds`).
/// A single skip never removes a taste (a profile saturates: tanh), explicit feedback outweighs inferred behaviour, and
/// an artist is only listed as disliked after an explicit dislike or repeated early skips.
TasteProfile buildTasteProfile(const std::vector<ListeningEvent>& events, std::int64_t now, double halfLifeSeconds);

/// The long-term profile of the whole history.
TasteProfile buildLongTermTaste(const std::vector<ListeningEvent>& events, std::int64_t now, const PulseConfig& config = {});
/// The profile of one sitting: only that session's events, fading fast.
TasteProfile buildSessionTaste(const std::vector<ListeningEvent>& events, const std::string& sessionId, std::int64_t now,
                               const PulseConfig& config = {});

} // namespace lyric::core
