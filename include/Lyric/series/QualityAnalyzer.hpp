#pragma once

#include "Lyric/series/MediaProbe.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace lyric::series {

/// One episode's probed technical info, as input to the analyser.
struct EpisodeMedia {
    int episodeNumber = 0;
    std::string path;
    MediaInfo info;
};

enum class AnomalyKind {
    Resolution,
    FrameRate,
    AudioCodec,
    AudioChannels,
};

/// One episode that deviates from the rest of its season.
struct Anomaly {
    AnomalyKind kind = AnomalyKind::Resolution;
    int episodeNumber = 0;
    std::string path;
    std::string expected;  ///< What most of the season has, e.g. "1920x1080".
    std::string actual;    ///< What this episode has, e.g. "1280x720".
};

struct QualityOptions {
    /// Need at least this many episodes with the attribute present before
    /// anything is flagged - with fewer, there's no meaningful "majority".
    std::size_t minEpisodes = 3;

    /// Widths within this fraction of the season's width count as the same
    /// resolution (letterboxed 1920x800 vs 1920x1080 share a width; 1280
    /// vs 1920 is a real difference).
    double widthTolerance = 0.05;
};

/// Compares every episode of ONE season against that season's majority and
/// flags the outliers in resolution, frame rate, audio codec and audio
/// channel count.
///
/// An attribute is only judged when a strict majority (more than half) of
/// the episodes agree on it; a 2-vs-2 split yields no flags, because
/// guessing which half is "wrong" would be arbitrary.
///
/// Frame rates are compared rounded to whole numbers, so 23.976 and 24 fps
/// (the same thing in practice) are not flagged against each other.
///
/// Result is sorted by episode number, then kind.
std::vector<Anomaly> findQualityAnomalies(const std::vector<EpisodeMedia>& episodes,
                                          const QualityOptions& options = {});

/// Short name for a kind: "resolution", "frame rate", "audio codec",
/// "audio channels".
std::string anomalyKindName(AnomalyKind kind);

/// One-line human description, e.g.
/// "E05 resolution: expected 1920x1080, found 1280x720".
std::string describeAnomaly(const Anomaly& anomaly);

} // namespace lyric::series
