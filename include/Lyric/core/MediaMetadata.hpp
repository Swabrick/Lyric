#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// What the library and the Now Playing screens need to display a track.
struct TrackMetadata {
    /// Never empty: if the file has no title tag this is the file name
    /// without its extension.
    std::string title;
    std::string artist;       ///< empty if untagged
    std::string album;        ///< empty if untagged
    std::string albumArtist;  ///< empty if untagged
    std::string genre;        ///< empty if untagged
    int year = 0;             ///< 0 if unknown
    int trackNumber = 0;      ///< 0 if unknown ("3/12" gives 3)
    double durationSeconds = 0.0;

    /// Lyrics stored inside the file's tags (ID3 USLT, Vorbis LYRICS, ...),
    /// plain text or LRC. Feed it to loadLyricsForTrack().
    std::string embeddedLyrics;
    bool hasEmbeddedCoverArt = false;
};

struct CoverArt {
    std::vector<std::uint8_t> bytes;  ///< the encoded image exactly as stored (JPEG, PNG, ...)
    std::string mimeType;             ///< e.g. "image/jpeg"
};

/// Reads tags and basic stream info without decoding any audio, so it is
/// fast enough to run over a whole library. Returns nullopt if the file
/// can't be opened as media.
std::optional<TrackMetadata> readMetadata(const std::string& path);

/// The track's artwork: the picture embedded in the file if there is one,
/// otherwise a `cover`/`folder`/`front`/`albumart` image (jpg, jpeg, png,
/// webp) in the same folder. nullopt if neither exists. Returns the ENCODED
/// image; decoding it (and the K-Means palette) is the UI layer's job.
std::optional<CoverArt> readCoverArt(const std::string& path);

} // namespace lyric::core
