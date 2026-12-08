#include "library_scan.hpp"

#include "Lyric/core/FileFingerprint.hpp"
#include "Lyric/core/MediaMetadata.hpp"

#include <algorithm>
#include <cstdio>

namespace lyric_mobile {

namespace {

void appendJsonString(std::string& out, const std::string& s) {
    out += '"';
    for (const unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

// "/a/b/Song.mp3" -> "Song"
std::string fileStem(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
        name.resize(dot);
    }
    return name;
}

}  // namespace

ScanSummary scanEntries(lyric::core::LibraryDatabase& db, const std::vector<ScanEntry>& entries,
                        std::atomic<int>& processed, const std::atomic<bool>& cancel) {
    SyncHooks hooks;
    hooks.readMetadata = [](const std::string& path) { return lyric::core::readMetadata(path); };
    hooks.fingerprint = [](const std::string& path) { return lyric::core::fileFingerprint(path); };
    return syncLibrary(db, entries, hooks, processed, cancel);
}

std::string tracksPageJson(const lyric::core::LibraryDatabase& db, int offset, int limit) {
    offset = std::max(0, offset);
    limit = std::clamp(limit, 1, 1000);
    const auto tracks = db.allTracks(limit, offset);

    std::string out = "{\"total\":" + std::to_string(db.trackCount()) + ",\"offset\":" + std::to_string(offset) +
                      ",\"tracks\":[";
    bool first = true;
    for (const auto& t : tracks) {
        if (!first) {
            out += ',';
        }
        first = false;
        out += "{\"id\":" + std::to_string(t.id) + ",\"path\":";
        appendJsonString(out, t.path);
        out += ",\"title\":";
        appendJsonString(out, t.title);
        out += ",\"artist\":";
        appendJsonString(out, t.artist);
        out += ",\"album\":";
        appendJsonString(out, t.album);
        out += ",\"albumArtist\":";
        appendJsonString(out, t.albumArtist);
        out += ",\"genre\":";
        appendJsonString(out, t.genre);
        out += ",\"year\":" + std::to_string(t.year);
        out += ",\"trackNumber\":" + std::to_string(t.trackNumber);
        out += ",\"durationMs\":" + std::to_string(static_cast<std::int64_t>(t.durationSeconds * 1000.0));
        out += ",\"playCount\":" + std::to_string(t.playCount);
        out += std::string(",\"liked\":") + (t.liked ? "true" : "false") + "}";
    }
    out += "]}";
    return out;
}

std::string currentTrackJson(const std::string& path, const std::optional<lyric::core::LibraryTrack>& track,
                             double audibleDurationSeconds, const QueueInfo& queue) {
    if (path.empty()) {
        return "{}";
    }
    const double seconds = audibleDurationSeconds > 0.0 ? audibleDurationSeconds : (track ? track->durationSeconds : 0.0);
    std::string out = "{\"path\":";
    appendJsonString(out, path);
    out += ",\"id\":" + std::to_string(track ? track->id : 0);
    out += ",\"title\":";
    appendJsonString(out, track && !track->title.empty() ? track->title : fileStem(path));
    out += ",\"artist\":";
    appendJsonString(out, track ? track->artist : std::string());
    out += ",\"album\":";
    appendJsonString(out, track ? track->album : std::string());
    out += ",\"durationMs\":" + std::to_string(static_cast<std::int64_t>(seconds * 1000.0));
    out += std::string(",\"hasNext\":") + (queue.hasNext ? "true" : "false");
    out += std::string(",\"hasPrevious\":") + (queue.hasPrevious ? "true" : "false");
    out += std::string(",\"shuffle\":") + (queue.shuffle ? "true" : "false");
    const int repeat = queue.repeat == lyric::core::RepeatMode::One ? 2 : queue.repeat == lyric::core::RepeatMode::All ? 1 : 0;
    out += ",\"repeat\":" + std::to_string(repeat);
    out += std::string(",\"liked\":") + (track && track->liked ? "true" : "false");
    out += ",\"context\":";
    appendJsonString(out, queue.contextKey);
    out += "}";
    return out;
}

}  // namespace lyric_mobile
