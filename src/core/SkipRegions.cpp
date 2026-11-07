#include "Lyric/core/SkipRegions.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

namespace {

constexpr double kMinRegionSeconds = 0.75;    // anything shorter is not worth a jump
constexpr double kMergeGapSeconds = 0.35;     // regions this close are really one
constexpr double kEdgeToleranceSeconds = 1.5; // "at the very start / end" of the song
constexpr double kMaxRemovedFraction = 0.6;   // more than this is a wrong report, not an edit

} // namespace

std::vector<SkipRegion> normalizeSkipRegions(std::vector<SkipRegion> regions, double durationSeconds) {
    std::vector<SkipRegion> clean;
    for (SkipRegion r : regions) {
        if (!std::isfinite(r.startSeconds) || !std::isfinite(r.endSeconds)) {
            continue;
        }
        r.startSeconds = std::max(0.0, r.startSeconds);
        if (durationSeconds > 0.0) {
            r.endSeconds = std::min(r.endSeconds, durationSeconds);
        }
        if (r.endSeconds - r.startSeconds < kMinRegionSeconds) {
            continue;
        }
        clean.push_back(r);
    }
    std::sort(clean.begin(), clean.end(),
              [](const SkipRegion& a, const SkipRegion& b) { return a.startSeconds < b.startSeconds; });

    std::vector<SkipRegion> merged;
    for (const SkipRegion& r : clean) {
        if (!merged.empty() && r.startSeconds <= merged.back().endSeconds + kMergeGapSeconds) {
            merged.back().endSeconds = std::max(merged.back().endSeconds, r.endSeconds);
        } else {
            merged.push_back(r);
        }
    }

    if (durationSeconds > 0.0) {
        double removed = 0.0;
        for (const SkipRegion& r : merged) {
            removed += r.endSeconds - r.startSeconds;
        }
        if (removed > durationSeconds * kMaxRemovedFraction) {
            return {};
        }
    }
    return merged;
}

TrackEdges effectiveEdges(const std::vector<SkipRegion>& regions, double durationSeconds) {
    TrackEdges edges;
    edges.endSeconds = durationSeconds > 0.0 ? durationSeconds : 0.0;
    for (const SkipRegion& r : regions) {
        if (r.startSeconds <= kEdgeToleranceSeconds) {
            edges.startSeconds = std::max(edges.startSeconds, r.endSeconds);
        }
    }
    if (durationSeconds > 0.0) {
        for (const SkipRegion& r : regions) {
            if (r.endSeconds >= durationSeconds - kEdgeToleranceSeconds) {
                edges.endSeconds = std::min(edges.endSeconds, r.startSeconds);
            }
        }
        if (edges.endSeconds <= edges.startSeconds) {
            // Nothing sensible is left between the two edges: play the song whole.
            edges.startSeconds = 0.0;
            edges.endSeconds = durationSeconds;
        }
    }
    return edges;
}

OutgoingFit fitOutgoingEnd(const std::vector<SkipRegion>& regions, double endSeconds, double windowSeconds,
                           double minFadeSeconds, double keepSeconds) {
    OutgoingFit fit;
    fit.endSeconds = endSeconds;
    if (endSeconds <= 0.0) {
        return fit;
    }
    // Each round either settles or moves the end to the start of a region, so it ends quickly.
    for (int round = 0; round < 16; ++round) {
        const SkipRegion* hit = nullptr;
        for (const SkipRegion& r : regions) {
            if (r.endSeconds <= fit.endSeconds - windowSeconds || r.startSeconds >= fit.endSeconds) {
                continue;  // wholly before the window, or after the end
            }
            hit = &r;      // the last overlapping region (they are sorted)
        }
        if (!hit) {
            return fit;
        }
        const double musicAfter = fit.endSeconds - hit->endSeconds;
        const double room = musicAfter - 2.0;  // margin: a beat-aligned fade may start up to a beat early
        if (musicAfter >= keepSeconds && room >= minFadeSeconds) {
            // The song carries on well past the region: keep it, and fade in the music after it.
            fit.fadeCapSeconds = std::min(fit.fadeCapSeconds, room);
            return fit;
        }
        fit.endSeconds = hit->startSeconds;  // little is left after it: the song ends at the region
        fit.fadeCapSeconds = 1.0e9;
        if (fit.endSeconds <= 0.0) {
            return fit;
        }
    }
    return fit;
}

double fitIncomingStart(const std::vector<SkipRegion>& regions, double startSeconds, double windowSeconds) {
    double start = startSeconds;
    for (int round = 0; round < 16; ++round) {
        bool moved = false;
        for (const SkipRegion& r : regions) {
            if (r.startSeconds < start + windowSeconds && r.endSeconds > start) {
                start = r.endSeconds;
                moved = true;
                break;
            }
        }
        if (!moved) {
            break;
        }
    }
    return start;
}

TrackAnalysis analysisForOutgoing(const TrackAnalysis& analysis, double endSeconds) {
    TrackAnalysis edited = analysis;
    if (endSeconds <= 0.0 || (analysis.durationSeconds > 0.0 && endSeconds >= analysis.durationSeconds - 1e-6)) {
        return edited;
    }
    edited.durationSeconds = endSeconds;
    if (edited.closingBeatSeconds && edited.beatPeriodSeconds > 0.0 && *edited.closingBeatSeconds > endSeconds) {
        // The beat grid goes on unchanged; use the last beat that still falls before the new end.
        const double back = std::ceil((*edited.closingBeatSeconds - endSeconds) / edited.beatPeriodSeconds);
        edited.closingBeatSeconds = *edited.closingBeatSeconds - back * edited.beatPeriodSeconds;
        if (*edited.closingBeatSeconds < 0.0) {
            edited.closingBeatSeconds.reset();
        }
    }
    edited.closingKey.reset();  // the key was measured on the end that is no longer played
    return edited;
}

TrackAnalysis analysisForIncoming(const TrackAnalysis& analysis, double startSeconds) {
    TrackAnalysis edited = analysis;
    if (startSeconds <= 0.0) {
        return edited;
    }
    if (edited.openingBeatSeconds && edited.beatPeriodSeconds > 0.0 && *edited.openingBeatSeconds < startSeconds) {
        const double forward = std::ceil((startSeconds - *edited.openingBeatSeconds) / edited.beatPeriodSeconds);
        edited.openingBeatSeconds = *edited.openingBeatSeconds + forward * edited.beatPeriodSeconds;
    }
    edited.openingKey.reset();  // the key was measured on the start that is no longer played
    return edited;
}

void SkipRegistry::set(const std::string& path, std::vector<SkipRegion> regions) {
    std::lock_guard<std::mutex> lock(mutex_);
    regions_[path] = std::move(regions);
    ++generation_;
}

std::vector<SkipRegion> SkipRegistry::get(const std::string& path) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = regions_.find(path);
    return it == regions_.end() ? std::vector<SkipRegion>{} : it->second;
}

bool SkipRegistry::known(const std::string& path) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return regions_.count(path) != 0;
}

void SkipRegistry::forget(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (regions_.erase(path) != 0) {
        ++generation_;
    }
}

void SkipRegistry::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!regions_.empty()) {
        regions_.clear();
        ++generation_;
    }
}

std::uint64_t SkipRegistry::generation() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return generation_;
}

} // namespace lyric::core
