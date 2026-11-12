#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lyric::core {

// Three levels of identity (see the Pulse blueprint, section 6):
//   * musical work   - the composition (workId): the same song by anyone;
//   * recording      - one particular performance (canonicalId): studio, live, acoustic, remix ... are different recordings;
//   * source upload  - what plays it: a YouTube video id, a file path (kept by DuplicateIndex / PulseStore).
// "Official Audio", "Lyrics", "Visualizer", "Topic" and "HD" are decorations of an upload, never part of the recording,
// while "live", "acoustic", "remix", "sped up", "slowed", "instrumental", "remastered", "radio edit" ... are kept.

/// What was read out of an upload's title and channel name.
struct ParsedTrack {
    std::string coreTitle;                    ///< folded (lower case, no accents or punctuation), without decorations, version words or featured artists
    std::string versionLabel;                 ///< version-defining words, folded and sorted ("" = the ordinary studio recording)
    std::string primaryArtist;                ///< folded; "- Topic" / "VEVO" channel decorations removed
    std::vector<std::string> featuredArtists; ///< folded
    bool artistWasInTitle = false;            ///< the title was "Artist - Song"
    bool channelWasTopic = false;             ///< the artist came from an auto-generated "- Topic" channel
};

/// Folds text for comparison: lower case, accents removed, punctuation turned into spaces, spaces collapsed.
std::string normalizeText(std::string_view utf8);

/// Reads an upload's title (and channel / artist) into its parts.
ParsedTrack parseTrack(std::string_view title, std::string_view artist);

struct IdentityInput {
    std::string title;
    std::string artist;
    std::string album;
    std::string isrc;
    std::int64_t durationMs = 0;
};

/// One recording, however many uploads of it exist.
struct RecordingIdentity {
    std::string canonicalId;      ///< "rec:" + a hash of (title, artist, version); stable between runs
    std::string workId;           ///< "work:" + a hash of the title alone
    std::string normalizedTitle;
    std::string normalizedArtist;
    std::string normalizedAlbum;
    std::string versionLabel;
    std::vector<std::string> featuredArtists;
    std::string isrc;
    std::int64_t durationMs = 0;
    double identityConfidence = 0.0;   ///< 0..1: how sure we are of the reading (low without an artist or a length)

    bool valid() const { return !canonicalId.empty(); }
};

RecordingIdentity makeIdentity(const IdentityInput& input);

/// "3:21" / "1:02:03" / "201" -> milliseconds (0 when it cannot be read).
std::int64_t parseDurationMs(std::string_view text);

} // namespace lyric::core
