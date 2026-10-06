#pragma once

#include <optional>
#include <string>

struct sqlite3; // forward declare - keeps sqlite3.h out of consumers

namespace lyric::video {

/// What's needed to resume playback exactly where it left off after a
/// crash or restart: which file, how far into it, and which audio/
/// subtitle tracks and subtitle delay were selected.
struct PlaybackState {
    std::string path;
    double positionSeconds = 0.0;
    int audioTrackId = -1;    // mpv track id; -1 = unset/default
    int subtitleTrackId = -1; // mpv track id; -1 = unset/default
    double subtitleDelaySeconds = 0.0;
};

/// Persists playback state to SQLite continuously (not just on clean
/// exit), so a crash or power loss loses at most the last save interval
/// of progress rather than the whole watch session - the handout's
/// "frame-accurate resume" requirement.
class PlaybackStateStore {
public:
    PlaybackStateStore();
    ~PlaybackStateStore();

    PlaybackStateStore(const PlaybackStateStore&) = delete;
    PlaybackStateStore& operator=(const PlaybackStateStore&) = delete;

    /// Opens (creating if needed) the database at `path`. Pass ":memory:"
    /// for a transient in-memory database (used by tests).
    bool open(const std::string& path);
    void close();

    /// Overwrites the stored state for `state.path` - one row per file,
    /// since resuming is per-file, not a single global "last played".
    bool save(const PlaybackState& state);

    /// Returns the saved state for `path`, or std::nullopt if this file
    /// has never been played (or has no saved state).
    std::optional<PlaybackState> load(const std::string& path);

private:
    bool ensureSchema();

    sqlite3* db_ = nullptr;
};

} // namespace lyric::video
