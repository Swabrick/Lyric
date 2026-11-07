#pragma once

#include "Lyric/core/TrackAnalyzer.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace lyric::core {

/// A stretch of a song that is not music (a spoken intro, a sponsor read, an end card ...) and should not
/// be played. Times are seconds on the song's OWN timeline (the unedited file / stream).
struct SkipRegion {
    double startSeconds = 0.0;
    double endSeconds = 0.0;
};

/// Cleans a list of regions that came from outside (a web service): drops broken or tiny ones, sorts them,
/// merges those that overlap or nearly touch, and clips them to the song. If what is left would remove most
/// of the song (a wrong or mismatched report), the whole list is dropped: it is safer to play too much
/// than to play almost nothing. `durationSeconds` may be 0 (unknown): then nothing is clipped.
std::vector<SkipRegion> normalizeSkipRegions(std::vector<SkipRegion> regions, double durationSeconds);

/// Where the audible part of a song begins and ends once its skip regions are taken out of the two edges.
/// A region that starts at (or within a second and a half of) the very beginning moves `startSeconds` past
/// it; one that reaches (or comes within a second and a half of) the very end moves `endSeconds` back to its
/// start. `endSeconds` is 0 when the duration is not known. Regions in the middle do not change either value.
struct TrackEdges {
    double startSeconds = 0.0;
    double endSeconds = 0.0;
};
TrackEdges effectiveEdges(const std::vector<SkipRegion>& regions, double durationSeconds);

/// Where the outgoing song's last audible moment should be so that a fade of up to `windowSeconds` that
/// ends there does not touch a region in the middle of the song. A region inside the window ends the song at
/// the region's start, unless a worthwhile stretch of music (>= `keepSeconds`) follows it: then the window is
/// narrowed instead (`fadeCapSeconds` is set to how long a fade may be, or left at +infinity).
struct OutgoingFit {
    double endSeconds = 0.0;
    double fadeCapSeconds = 1.0e9;
};
OutgoingFit fitOutgoingEnd(const std::vector<SkipRegion>& regions, double endSeconds, double windowSeconds,
                           double minFadeSeconds, double keepSeconds = 20.0);

/// Where the incoming song should be entered: at `startSeconds`, or after any region that begins inside the
/// first `windowSeconds` of the fade.
double fitIncomingStart(const std::vector<SkipRegion>& regions, double startSeconds, double windowSeconds);

/// The planner's view of a song as the OUTGOING one when its audible part ends at `endSeconds` (earlier
/// than the file's end): the end, the last beat before it and the closing key are adjusted. Returns the
/// analysis unchanged when `endSeconds` is 0 or not before the duration.
TrackAnalysis analysisForOutgoing(const TrackAnalysis& analysis, double endSeconds);

/// The planner's view of a song as the INCOMING one when its audible part begins at `startSeconds` (later
/// than the file's start): the first beat on or after it, and the opening key, are adjusted.
TrackAnalysis analysisForIncoming(const TrackAnalysis& analysis, double startSeconds);

/// The skip regions the engine should apply to each song, by the song's engine path. Thread-safe: the
/// network code fills it on one thread while the engine thread reads it.
class SkipRegistry {
public:
    /// Replaces the regions of `path`. An empty list records "looked, nothing to skip".
    void set(const std::string& path, std::vector<SkipRegion> regions);
    std::vector<SkipRegion> get(const std::string& path) const;
    bool known(const std::string& path) const;
    void forget(const std::string& path);
    void clear();

    /// Increases whenever anything is set, so a reader can notice that its copy is out of date cheaply.
    std::uint64_t generation() const;

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::vector<SkipRegion>> regions_;
    std::uint64_t generation_ = 0;
};

} // namespace lyric::core
