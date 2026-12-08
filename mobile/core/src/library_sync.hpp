#pragma once

// Brings the library database up to date from a listing of the files on the phone, and keeps the identity of a
// song when its file moves. No dependency on FFmpeg: reading tags and fingerprints come in through [SyncHooks],
// so the rules can be tested with a fake phone.
//
// The rules (PRD FR-LB-03, 04, 10, 11):
//   - A listed file that is new is added, UNLESS its content is that of a song whose old path was not listed:
//     then the file was moved or renamed, and the song keeps its row (id, likes, plays, playlist places).
//   - A listed file whose size or time changed is read again.
//   - Nothing is ever deleted. After a complete scan, songs that were not listed are marked unavailable
//     ("Not on this device"); songs that came back become available again.
//   - An empty listing changes nothing (it more likely means "permission lost" than "no music").

#include "Lyric/core/LibraryDatabase.hpp"
#include "Lyric/core/MediaMetadata.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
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
    int missing = 0;    // songs in the library that this listing did not mention: they are marked unavailable, NOT deleted
    int moved = 0;      // files recognised by content as songs that were already known under another path
    bool cancelled = false;
};

struct SyncHooks {
    /// Reads the tags and duration of a file; nullopt when it is not readable media.
    std::function<std::optional<lyric::core::TrackMetadata>(const std::string& path)> readMetadata;
    /// The content fingerprint of a file ("" when it cannot be read).
    std::function<std::string(const std::string& path)> fingerprint;
};

/// Call from a worker thread. `processed` counts entries as they are handled, so another thread can show progress.
/// When `cancel` becomes true it stops early; `missing` is then left 0 and availability is not touched.
ScanSummary syncLibrary(lyric::core::LibraryDatabase& db, const std::vector<ScanEntry>& entries, const SyncHooks& hooks,
                        std::atomic<int>& processed, const std::atomic<bool>& cancel);

}  // namespace lyric_mobile
