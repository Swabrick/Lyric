#pragma once

#include "Lyric/series/MediaProbe.hpp"
#include "Lyric/series/QualityAnalyzer.hpp"

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lyric::series {

/// One episode file as the Series screen shows it.
struct EpisodeEntry {
    int number = 0;
    std::optional<int> endNumber;       ///< Set for multi-episode files ("S01E01-E02").
    std::string path;                   ///< UTF-8.
    std::string fileName;               ///< UTF-8, without the folder.
    std::optional<MediaInfo> info;      ///< Probe result, if the file could be read.
    std::vector<Anomaly> anomalies;     ///< How this episode differs from the rest of its season.
};

struct SeasonEntry {
    int number = 0;
    bool numberInferred = false;
    std::vector<EpisodeEntry> episodes;     ///< Sorted by episode number.
    std::vector<int> missingEpisodes;
    std::vector<int> duplicateEpisodes;
    std::string missingText;                ///< e.g. "4, 7-8" (empty when nothing is missing)
    int anomalyCount = 0;                   ///< Episodes that differ in quality from the rest of the season.
};

struct ShowEntry {
    std::string name;
    std::vector<SeasonEntry> seasons;       ///< Sorted by season number.
    int episodeCount = 0;
    int missingCount = 0;
    int anomalyCount = 0;
};

struct SeriesSnapshot {
    std::vector<ShowEntry> shows;           ///< Sorted by name (case-insensitive).
    std::vector<std::string> unparsed;      ///< Video files whose names could not be understood.
    std::size_t fileCount = 0;
};

/// Builds the Series screen's data: scans video folders, groups the files by
/// show -> season -> episode (SeriesCatalogue), flags missing episodes, probes
/// each file and flags quality anomalies per season (QualityAnalyzer).
/// Qt-free and testable: the probe is injectable, so tests need no real video.
class SeriesLibrary {
public:
    using ProbeFunction = std::function<std::optional<MediaInfo>(const std::string& utf8Path)>;
    /// Called as probing advances: (files done, files total).
    using ProgressFunction = std::function<void(std::size_t done, std::size_t total)>;

    explicit SeriesLibrary(ProbeFunction probe = [](const std::string& p) { return probeMedia(p); });

    /// Scans `folders` (recursively). Files that are reachable through several
    /// folders count once. `cancel`, if set to true meanwhile, stops early
    /// and returns what was found so far.
    SeriesSnapshot scan(const std::vector<std::filesystem::path>& folders,
                        const std::atomic<bool>* cancel = nullptr,
                        const ProgressFunction& progress = {}) const;

    /// Builds a snapshot from an explicit list of files (used by tests and drops).
    SeriesSnapshot build(const std::vector<std::string>& utf8Files,
                         const std::atomic<bool>* cancel = nullptr,
                         const ProgressFunction& progress = {}) const;

private:
    ProbeFunction probe_;
};

/// The episode that follows `currentPath` in the same show: the next number of
/// the same season, else the first episode of the next season. Empty if the
/// file is not in the snapshot or was the last one.
std::string nextEpisodePath(const SeriesSnapshot& snapshot, const std::string& currentPath);

/// The first episode of the first season of `showName` (empty if unknown).
std::string firstEpisodePath(const SeriesSnapshot& snapshot, const std::string& showName);

/// Short quality badges for an episode, e.g. {"1080p", "24 fps", "5.1"}.
std::vector<std::string> qualityBadges(const MediaInfo& info);

/// True for the video file types the Series screen scans.
bool isSeriesVideoFile(const std::filesystem::path& path);

} // namespace lyric::series
