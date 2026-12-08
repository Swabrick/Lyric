#pragma once

// Mobile-only library helpers over the shared core: bring the library database up to date from a listing
// the Android shell supplies (TRD 5.3), and read it back a page at a time.

#include "Lyric/core/LibraryDatabase.hpp"
#include "library_sync.hpp"
#include "queue_controller.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lyric_mobile {

/// syncLibrary with the real tag reader and fingerprint (library_sync.hpp has the rules).
ScanSummary scanEntries(lyric::core::LibraryDatabase& db, const std::vector<ScanEntry>& entries,
                        std::atomic<int>& processed, const std::atomic<bool>& cancel);

/// {"total":N,"offset":O,"tracks":[{...},...]} with songs ordered by artist, album, track number, title.
std::string tracksPageJson(const lyric::core::LibraryDatabase& db, int offset, int limit);

/// The audible song as JSON (see lyric_current_track_json). `track` is its library row, if it has one.
std::string currentTrackJson(const std::string& path, const std::optional<lyric::core::LibraryTrack>& track,
                             double audibleDurationSeconds, const QueueInfo& queue);

}  // namespace lyric_mobile
