#include "Lyric/core/ShuffleDatabase.hpp"

#include <sqlite3.h>

#include <iostream>

namespace lyric::core {

ShuffleDatabase::ShuffleDatabase() = default;

ShuffleDatabase::~ShuffleDatabase() {
    close();
}

bool ShuffleDatabase::open(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: failed to open '" << path << "': " << sqlite3_errmsg(db_) << "\n";
        close();
        return false;
    }

    // WAL + synchronous=NORMAL is the standard "fast but still durable"
    // SQLite combination - deck writes don't need a full fsync every
    // single time to survive a crash.
    sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    return ensureSchema();
}

void ShuffleDatabase::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool ShuffleDatabase::ensureSchema() {
    static const char* kSchema = R"SQL(
        CREATE TABLE IF NOT EXISTS tracks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            path TEXT NOT NULL,
            content_hash TEXT NOT NULL,
            file_id INTEGER NOT NULL DEFAULT 0,
            file_size INTEGER NOT NULL,
            UNIQUE(content_hash, file_size)
        );

        CREATE TABLE IF NOT EXISTS deck_unplayed (
            position INTEGER PRIMARY KEY,
            track_id INTEGER NOT NULL REFERENCES tracks(id)
        );

        CREATE TABLE IF NOT EXISTS deck_played (
            position INTEGER PRIMARY KEY,
            track_id INTEGER NOT NULL REFERENCES tracks(id)
        );
    )SQL";

    char* errorMessage = nullptr;
    if (sqlite3_exec(db_, kSchema, nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: failed to create schema: "
                  << (errorMessage ? errorMessage : "unknown error") << "\n";
        sqlite3_free(errorMessage);
        return false;
    }
    return true;
}

std::int64_t ShuffleDatabase::upsertTrack(const std::string& path, const std::string& contentHash,
                                           std::uint64_t fileId, std::uint64_t fileSize) {
    static const char* kSql = R"SQL(
        INSERT INTO tracks (path, content_hash, file_id, file_size)
        VALUES (?1, ?2, ?3, ?4)
        ON CONFLICT(content_hash, file_size) DO UPDATE SET path = excluded.path, file_id = excluded.file_id
        RETURNING id;
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: upsertTrack prepare failed: " << sqlite3_errmsg(db_) << "\n";
        return -1;
    }

    sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, contentHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(fileId));
    sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(fileSize));

    std::int64_t id = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        id = sqlite3_column_int64(stmt, 0);
    } else {
        std::cerr << "ShuffleDatabase: upsertTrack step failed: " << sqlite3_errmsg(db_) << "\n";
    }

    sqlite3_finalize(stmt);
    return id;
}

std::optional<TrackRecord> ShuffleDatabase::findTrackByHash(const std::string& contentHash, std::uint64_t fileSize) {
    static const char* kSql =
        "SELECT id, path, content_hash, file_id, file_size FROM tracks WHERE content_hash = ?1 AND file_size = ?2;";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }

    sqlite3_bind_text(stmt, 1, contentHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(fileSize));

    std::optional<TrackRecord> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        TrackRecord record;
        record.id = sqlite3_column_int64(stmt, 0);
        record.path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        record.contentHash = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        record.fileId = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 3));
        record.fileSize = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 4));
        result = record;
    }

    sqlite3_finalize(stmt);
    return result;
}

std::vector<TrackRecord> ShuffleDatabase::allTracks() {
    static const char* kSql = "SELECT id, path, content_hash, file_id, file_size FROM tracks ORDER BY id;";

    sqlite3_stmt* stmt = nullptr;
    std::vector<TrackRecord> results;
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return results;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        TrackRecord record;
        record.id = sqlite3_column_int64(stmt, 0);
        record.path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        record.contentHash = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        record.fileId = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 3));
        record.fileSize = static_cast<std::uint64_t>(sqlite3_column_int64(stmt, 4));
        results.push_back(std::move(record));
    }

    sqlite3_finalize(stmt);
    return results;
}

namespace {

bool saveDeck(sqlite3* db, const char* tableName, const std::vector<std::int64_t>& trackIds) {
    // Replacing a deck is ONE atomic step, delete included: if anything fails (or the process dies) part way, the
    // old deck is exactly as it was. Deleting first in its own auto-committed statement would leave an empty
    // deck behind, which is the one thing this database exists to prevent.
    //
    // A SAVEPOINT rather than BEGIN: with no transaction open it is a transaction of its own, and when the caller
    // already has one open (a scan that saves several things together) it nests inside it. BEGIN would fail there.
    const std::string insertSql = std::string("INSERT INTO ") + tableName + " (position, track_id) VALUES (?1, ?2);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, insertSql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: saveDeck prepare failed: " << sqlite3_errmsg(db) << "\n";
        return false;  // nothing has been touched yet
    }

    char* errorMessage = nullptr;
    if (sqlite3_exec(db, "SAVEPOINT save_deck;", nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: saveDeck begin failed: " << (errorMessage ? errorMessage : "unknown") << "\n";
        sqlite3_free(errorMessage);
        sqlite3_finalize(stmt);
        return false;
    }

    const std::string deleteSql = std::string("DELETE FROM ") + tableName + ";";
    bool ok = sqlite3_exec(db, deleteSql.c_str(), nullptr, nullptr, &errorMessage) == SQLITE_OK;
    if (!ok) {
        std::cerr << "ShuffleDatabase: saveDeck delete failed: " << (errorMessage ? errorMessage : "unknown") << "\n";
        sqlite3_free(errorMessage);
    }

    for (std::size_t i = 0; ok && i < trackIds.size(); ++i) {
        sqlite3_reset(stmt);
        sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(i));
        sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(trackIds[i]));
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            std::cerr << "ShuffleDatabase: saveDeck insert failed: " << sqlite3_errmsg(db) << "\n";
            ok = false;
        }
    }
    sqlite3_finalize(stmt);

    if (ok && sqlite3_exec(db, "RELEASE save_deck;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        std::cerr << "ShuffleDatabase: saveDeck commit failed: " << sqlite3_errmsg(db) << "\n";
        ok = false;
    }
    if (!ok) {
        sqlite3_exec(db, "ROLLBACK TO save_deck;", nullptr, nullptr, nullptr);  // undo this save only
        sqlite3_exec(db, "RELEASE save_deck;", nullptr, nullptr, nullptr);
    }
    return ok;
}

std::vector<std::int64_t> loadDeck(sqlite3* db, const char* tableName) {
    const std::string selectSql = std::string("SELECT track_id FROM ") + tableName + " ORDER BY position;";

    sqlite3_stmt* stmt = nullptr;
    std::vector<std::int64_t> result;
    if (sqlite3_prepare_v2(db, selectSql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        return result;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        result.push_back(sqlite3_column_int64(stmt, 0));
    }

    sqlite3_finalize(stmt);
    return result;
}

} // namespace

bool ShuffleDatabase::saveUnplayedDeck(const std::vector<std::int64_t>& trackIds) {
    return saveDeck(db_, "deck_unplayed", trackIds);
}

bool ShuffleDatabase::savePlayedDeck(const std::vector<std::int64_t>& trackIds) {
    return saveDeck(db_, "deck_played", trackIds);
}

std::vector<std::int64_t> ShuffleDatabase::loadUnplayedDeck() {
    return loadDeck(db_, "deck_unplayed");
}

std::vector<std::int64_t> ShuffleDatabase::loadPlayedDeck() {
    return loadDeck(db_, "deck_played");
}

} // namespace lyric::core
