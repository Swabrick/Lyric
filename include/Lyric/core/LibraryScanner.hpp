#pragma once

#include "Lyric/core/LibraryDatabase.hpp"

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

namespace lyric::core {

/// True if the file name has an audio extension the player can open
/// (mp3, flac, wav, ogg, opus, m4a, ...). Case-insensitive.
bool hasAudioExtension(const std::filesystem::path& path);

struct ScanProgress {
    int filesSeen = 0;
    int filesTotal = 0;   // counted before the slow part starts, so a percentage can be shown
    std::string currentFile;  // UTF-8
};

struct ScanResult {
    int added = 0;
    int updated = 0;      // files that had changed since the last scan
    int unchanged = 0;    // skipped without reading their tags
    int removed = 0;      // files that no longer exist
    int failed = 0;       // looked like audio but could not be read
    bool cancelled = false;
    /// False when the folder could not be looked at in full (unplugged drive, a read error part way): nothing is
    /// forgotten after such a scan, because songs that were not visited are not necessarily gone.
    bool complete = true;
};

/// Walks `folder` (UTF-8) and brings the library up to date: new files are
/// added, changed ones re-read, deleted ones removed. Files whose size and
/// modification time are unchanged are not re-read, so a re-scan of a big
/// library is quick. Call from a worker thread; `cancel` may be set from
/// another thread to stop early (nothing is removed from the library then).
ScanResult scanFolder(LibraryDatabase& db, const std::string& folder,
                      const std::function<void(const ScanProgress&)>& onProgress = {},
                      const std::atomic<bool>* cancel = nullptr);

} // namespace lyric::core
