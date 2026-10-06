#pragma once

#include <optional>
#include <string>

namespace lyric::series {

/// What could be worked out about a video file purely from its NAME
/// (no file contents are read).
struct ParsedEpisode {
    /// Cleaned-up show title taken from the text before the episode
    /// marker, e.g. "The-Boondocks-s3-e2_1080p.mp4" -> "The Boondocks".
    /// Empty if the filename has no title before the marker (e.g. a bare
    /// "S01E02.mkv") - the caller should fall back to the folder name.
    std::string showName;

    /// Season number if the filename states one (S01E05, 1x05, ...).
    /// std::nullopt for names like "[Group]_Show_-_05_1080p.mkv", which
    /// only carry an episode number.
    std::optional<int> season;

    int episode = 0;

    /// Set for multi-episode files (S01E05E06, S01E05-E06): the LAST
    /// episode the file covers. `episode` is then the first.
    std::optional<int> episodeEnd;

    /// True for "- 05" / "Ep 05" style names. Fansub releases often count
    /// episodes continuously across seasons (13, 14, 15... in season 2),
    /// so the catalogue treats gap detection for these more carefully.
    bool absoluteNumbering = false;
};

/// Extracts season/episode information from a filename (a full path is
/// fine too - only the last path component is examined). Pass the name
/// WITH its extension.
///
/// Recognised styles (case-insensitive):
///   S01E05, s3-e2, S01.E05        season + episode
///   S01E05E06, S01E05-E06         multi-episode file
///   1x05                          season x episode
///   Season 2 Episode 3            spelled out
///   [Group]_Show_-_05_1080p       absolute episode number after " - "
///   Show Ep 05, Show Episode 05   absolute episode number
///
/// Returns std::nullopt if no episode marker is found (e.g. a movie).
std::optional<ParsedEpisode> parseFilename(const std::string& filenameOrPath);

/// Recognises a season FOLDER name ("Season 1", "Season 02", "S2",
/// "Specials" -> season 0) and returns its number.
std::optional<int> parseSeasonFolder(const std::string& folderName);

/// Turns a display name into a grouping key so that "The Boondocks",
/// "the.boondocks" and "The-Boondocks" all land in the same show:
/// lower-cases and keeps only letters and digits.
std::string normaliseShowKey(const std::string& showName);

} // namespace lyric::series
