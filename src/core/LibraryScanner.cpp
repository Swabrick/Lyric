#include "Lyric/core/LibraryScanner.hpp"

#include "Lyric/core/MediaMetadata.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <set>
#include <vector>

namespace lyric::core {

namespace fs = std::filesystem;

namespace {

constexpr int kCommitEvery = 100;  // files per database transaction

std::int64_t toSeconds(const fs::file_time_type& t) {
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

} // namespace

bool hasAudioExtension(const fs::path& path) {
    static const std::set<std::string> kExtensions = {
        ".mp3", ".flac", ".wav", ".ogg", ".opus", ".m4a", ".aac", ".wma", ".aiff", ".aif", ".ape", ".alac", ".mka", ".wv",
    };
    std::string ext = pathToUtf8(path.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return kExtensions.count(ext) > 0;
}

ScanResult scanFolder(LibraryDatabase& db, const std::string& folder,
                      const std::function<void(const ScanProgress&)>& onProgress, const std::atomic<bool>* cancel) {
    ScanResult result;
    const fs::path root = pathFromUtf8(folder);

    // Pass 1: find the audio files, so progress can be shown as a percentage.
    std::vector<fs::path> files;
    std::error_code ec;
    if (!fs::is_directory(root, ec) || ec) {
        result.complete = false;  // a drive that is not plugged in, a renamed folder: say nothing about its songs
        return result;
    }
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    if (ec) {
        result.complete = false;
        return result;
    }
    while (it != end) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            return result;
        }
        std::error_code entryEc;
        if (it->is_regular_file(entryEc) && hasAudioExtension(it->path())) {
            files.push_back(it->path());
        }
        it.increment(ec);
        if (ec) {
            result.complete = false;  // the walk stopped part way (a disconnected share): what was not visited is not "gone"
            break;
        }
    }

    // Pass 2: read what is new or changed.
    ScanProgress progress;
    progress.filesTotal = static_cast<int>(files.size());
    std::set<std::string> present;
    int sinceCommit = 0;
    db.beginBatch();
    for (const fs::path& file : files) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }
        const std::string utf8 = pathToUtf8(file);
        present.insert(utf8);
        ++progress.filesSeen;
        progress.currentFile = utf8;
        if (onProgress) {
            onProgress(progress);
        }

        std::error_code statEc;
        const std::int64_t modified = toSeconds(fs::last_write_time(file, statEc));
        std::error_code sizeEc;
        const std::int64_t size = static_cast<std::int64_t>(fs::file_size(file, sizeEc));
        if (statEc || sizeEc) {
            ++result.failed;  // seen, but its date or size cannot be read now: keep whatever the library knows of it
            continue;
        }
        const std::optional<FileStamp> known = db.stampFor(utf8);
        if (known && known->modifiedAt == modified && known->sizeBytes == size) {
            ++result.unchanged;
            continue;
        }

        const auto meta = readMetadata(utf8);
        if (!meta) {
            ++result.failed;  // not readable right now (still being written, locked): the file is there, so its record stays
            continue;
        }
        LibraryTrack track;
        track.path = utf8;
        track.title = meta->title;
        track.artist = meta->artist;
        track.album = meta->album;
        track.albumArtist = meta->albumArtist;
        track.genre = meta->genre;
        track.year = meta->year;
        track.trackNumber = meta->trackNumber;
        track.durationSeconds = meta->durationSeconds;
        track.modifiedAt = modified;
        track.sizeBytes = size;
        db.upsertTrack(track);
        known ? ++result.updated : ++result.added;

        if (++sinceCommit >= kCommitEvery) {
            db.commitBatch();
            db.beginBatch();
            sinceCommit = 0;
        }
    }
    db.commitBatch();

    // Files that vanished are only forgotten after a complete scan.
    if (!result.cancelled && result.complete) {
        result.removed = db.removeTracksNotIn(folder, present);
    }
    return result;
}

} // namespace lyric::core
