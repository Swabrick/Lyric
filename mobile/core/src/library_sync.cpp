#include "library_sync.hpp"

#include <algorithm>
#include <set>

namespace lyric_mobile {

namespace {
constexpr int kBatchSize = 200;  // one transaction per 200 files (TRD 17.4 B)
}

ScanSummary syncLibrary(lyric::core::LibraryDatabase& db, const std::vector<ScanEntry>& entries, const SyncHooks& hooks,
                        std::atomic<int>& processed, const std::atomic<bool>& cancel) {
    ScanSummary out;
    std::set<std::string> listed;
    for (const ScanEntry& e : entries) {
        listed.insert(e.path);
    }

    int inBatch = 0;
    db.beginBatch();
    for (const ScanEntry& e : entries) {
        if (cancel.load()) {
            out.cancelled = true;
            break;
        }
        const auto stamp = db.stampFor(e.path);
        if (stamp && stamp->modifiedAt == e.modifiedAt && stamp->sizeBytes == e.sizeBytes) {
            ++out.unchanged;
            // A song from before fingerprints existed gets its fingerprint now, so a later move can be recognised.
            if (const auto row = db.track(e.path); row && row->fingerprint.empty()) {
                const std::string fp = hooks.fingerprint(e.path);
                if (!fp.empty()) {
                    db.setFingerprint(row->id, fp);
                }
            }
        } else {
            std::string fp = hooks.fingerprint(e.path);
            bool wasMoved = false;
            if (!stamp && !fp.empty()) {
                // New path. Is this a song we already know whose old file is gone?
                for (const auto& candidate : db.tracksWithFingerprint(fp)) {
                    if (candidate.path != e.path && listed.count(candidate.path) == 0) {
                        wasMoved = db.movePath(candidate.id, e.path);
                        break;
                    }
                }
            }
            if (const auto meta = hooks.readMetadata(e.path)) {
                lyric::core::LibraryTrack t;
                t.path = e.path;
                t.title = meta->title;
                t.artist = meta->artist;
                t.album = meta->album;
                t.albumArtist = meta->albumArtist;
                t.genre = meta->genre;
                t.year = meta->year;
                t.trackNumber = meta->trackNumber;
                t.durationSeconds = meta->durationSeconds;
                t.modifiedAt = e.modifiedAt;
                t.sizeBytes = e.sizeBytes;
                t.fingerprint = std::move(fp);
                db.upsertTrack(t);  // keeps added-at, play count, likes and playlist places of a song that is already there
                if (wasMoved) {
                    ++out.moved;
                } else if (stamp) {
                    ++out.updated;
                } else {
                    ++out.added;
                }
            } else {
                ++out.failed;
            }
        }
        processed.fetch_add(1);
        if (++inBatch >= kBatchSize) {
            db.commitBatch();
            db.beginBatch();
            inBatch = 0;
        }
    }
    db.commitBatch();

    if (!out.cancelled && !entries.empty()) {
        out.missing = db.markAvailability(listed);
    }
    return out;
}

}  // namespace lyric_mobile
