#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

struct LyricLine {
    /// When the line starts, in seconds from the start of the track.
    /// Always -1 for lyrics that are not time-synced.
    double timeSeconds = -1.0;
    /// May be empty: LRC files use empty lines to mark instrumental gaps.
    std::string text;
};

struct Lyrics {
    /// True if every line carries a timestamp (an LRC file); false for
    /// plain text, which the UI should show as static text.
    bool synced = false;
    std::vector<LyricLine> lines;  ///< sorted by time when synced
};

/// Parses LRC text. Understands:
///   [mm:ss.xx]  [mm:ss.xxx]  [mm:ss]  [mm:ss:xx]  and several stamps on one line
///   [offset:+500] (milliseconds; positive = lyrics appear earlier)
///   metadata tags ([ti:], [ar:], [al:], [by:] ...), which are ignored
///   enhanced word stamps like <00:12.30>, which are stripped from the text
/// Handles a UTF-8 byte-order mark and Windows (CRLF) line endings. Text with
/// no timestamps at all is returned as unsynced lyrics, one entry per line.
/// Returns nullopt if there is no usable text.
std::optional<Lyrics> parseLyrics(const std::string& text);

/// Lyrics for the audio file at `audioPath`: a sidecar `.lrc` with the same
/// name next to it wins; otherwise `embeddedLyrics` (the tag text, if any) is
/// parsed - which may itself be LRC or plain text. nullopt if neither exists.
std::optional<Lyrics> loadLyricsForTrack(const std::string& audioPath, const std::string& embeddedLyrics = {});

/// Index of the line that should be highlighted at `positionSeconds`: the last
/// line whose time is at or before it. -1 before the first line, and always -1
/// for unsynced lyrics. O(log n), so it is fine to call every UI frame.
int currentLyricIndex(const Lyrics& lyrics, double positionSeconds);

} // namespace lyric::core
