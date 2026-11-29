#pragma once

// Mobile-only library helpers over the shared core: bring the library database up to date from a listing
// the Android shell supplies (TRD 5.3), and read it back a page at a time.

#include "Lyric/core/LibraryDatabase.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lyric_mobile {

struct ScanEntry {
    std::string path;  // UTF-8
    std::int64_t sizeBytes = 0;
    std::int64_t modifiedAt = 0;  // the listing's own unit; only compared with what an earlier scan stored
};

struct ScanSummary {
    int added = 0;
    int updated = 0;    // listed files whose size or time changed since the last scan
    int unchanged = 0;  // skipped without reading their tags
    int failed = 0;     // listed, but the core could not read them as media (no row is stored)
    int missing = 0;    // songs in the library that this listing did not mention. NOTHING is deleted.
    bool cancelled = false;
};

/// Adds new files, re-reads changed ones and skips the rest. Never removes a song: a song that is not in the
/// listing is only counted in `missing` (PRD FR-LB-04: missing songs become unavailable, they are not lost).
/// `processed` counts entries as they are handled, so another thread can show progress.
/// Call from a worker thread. When `cancel` becomes true it stops early and `missing` is left 0.
ScanSummary scanEntries(lyric::core::LibraryDatabase& db, const std::vector<ScanEntry>& entries,
                        std::atomic<int>& processed, const std::atomic<bool>& cancel);

/// {"total":N,"offset":O,"tracks":[{...},...]} with songs ordered by artist, album, track number, title.
std::string tracksPageJson(const lyric::core::LibraryDatabase& db, int offset, int limit);

/// The audible song as JSON (see lyric_current_track_json). `track` is its library row, if it has one.
std::string currentTrackJson(const std::string& path, const std::optional<lyric::core::LibraryTrack>& track,
                             double audibleDurationSeconds, int queueIndex, int queueCount);

}  // namespace lyric_mobile
