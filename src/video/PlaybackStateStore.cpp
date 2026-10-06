#include "Lyric/video/PlaybackStateStore.hpp"

#include <sqlite3.h>

#include <iostream>

namespace lyric::video {

PlaybackStateStore::PlaybackStateStore() = default;

PlaybackStateStore::~PlaybackStateStore() {
    close();
}

bool PlaybackStateStore::open(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::cerr << "PlaybackStateStore: failed to open '" << path << "': " << sqlite3_errmsg(db_) << "\n";
        close();
        return false;
    }

    sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    return ensureSchema();
}

void PlaybackStateStore::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool PlaybackStateStore::ensureSchema() {
    static const char* kSchema = R"SQL(
        CREATE TABLE IF NOT EXISTS playback_state (
            path TEXT PRIMARY KEY,
            position_seconds REAL NOT NULL,
            audio_track_id INTEGER NOT NULL DEFAULT -1,
            subtitle_track_id INTEGER NOT NULL DEFAULT -1,
            subtitle_delay_seconds REAL NOT NULL DEFAULT 0,
            updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now'))
        );
    )SQL";

    char* errorMessage = nullptr;
    if (sqlite3_exec(db_, kSchema, nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        std::cerr << "PlaybackStateStore: failed to create schema: "
                  << (errorMessage ? errorMessage : "unknown error") << "\n";
        sqlite3_free(errorMessage);
        return false;
    }
    return true;
}

bool PlaybackStateStore::save(const PlaybackState& state) {
    static const char* kSql = R"SQL(
        INSERT INTO playback_state
            (path, position_seconds, audio_track_id, subtitle_track_id, subtitle_delay_seconds, updated_at)
        VALUES (?1, ?2, ?3, ?4, ?5, strftime('%s','now'))
        ON CONFLICT(path) DO UPDATE SET
            position_seconds = excluded.position_seconds,
            audio_track_id = excluded.audio_track_id,
            subtitle_track_id = excluded.subtitle_track_id,
            subtitle_delay_seconds = excluded.subtitle_delay_seconds,
            updated_at = excluded.updated_at;
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "PlaybackStateStore: save prepare failed: " << sqlite3_errmsg(db_) << "\n";
        return false;
    }

    sqlite3_bind_text(stmt, 1, state.path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, state.positionSeconds);
    sqlite3_bind_int(stmt, 3, state.audioTrackId);
    sqlite3_bind_int(stmt, 4, state.subtitleTrackId);
    sqlite3_bind_double(stmt, 5, state.subtitleDelaySeconds);

    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) {
        std::cerr << "PlaybackStateStore: save step failed: " << sqlite3_errmsg(db_) << "\n";
    }

    sqlite3_finalize(stmt);
    return ok;
}

std::optional<PlaybackState> PlaybackStateStore::load(const std::string& path) {
    static const char* kSql =
        "SELECT path, position_seconds, audio_track_id, subtitle_track_id, subtitle_delay_seconds "
        "FROM playback_state WHERE path = ?1;";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }

    sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<PlaybackState> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        PlaybackState state;
        state.path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        state.positionSeconds = sqlite3_column_double(stmt, 1);
        state.audioTrackId = sqlite3_column_int(stmt, 2);
        state.subtitleTrackId = sqlite3_column_int(stmt, 3);
        state.subtitleDelaySeconds = sqlite3_column_double(stmt, 4);
        result = state;
    }

    sqlite3_finalize(stmt);
    return result;
}

} // namespace lyric::video
