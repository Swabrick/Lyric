#include "Lyric/core/LibraryDatabase.hpp"

#include "Lyric/core/TextFold.hpp"

#include <sqlite3.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

namespace lyric::core {

namespace {

// A text for the inside of an SQL string literal: every single quote doubled.
std::string sqlQuote(const std::string& text) {
    std::string out;
    for (const char c : text) {
        out += c;
        if (c == '\'') out += '\'';
    }
    return out;
}

constexpr const char* kTrackColumns =
    "id,path,title,artist,album,album_artist,genre,year,track_no,duration,mtime,size,added_at,last_played,play_count,liked,"
    "fingerprint,available";

std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// A prepared statement that cleans up after itself.
class Statement {
public:
    Statement(sqlite3* db, const std::string& sql) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK) {
            stmt_ = nullptr;
        }
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    bool ok() const { return stmt_ != nullptr; }
    void text(int index, const std::string& value) {
        sqlite3_bind_text(stmt_, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    }
    void integer(int index, std::int64_t value) { sqlite3_bind_int64(stmt_, index, value); }
    void real(int index, double value) { sqlite3_bind_double(stmt_, index, value); }
    bool row() { return stmt_ && sqlite3_step(stmt_) == SQLITE_ROW; }
    bool done() { return stmt_ && sqlite3_step(stmt_) == SQLITE_DONE; }

    std::string str(int column) const {
        const unsigned char* t = sqlite3_column_text(stmt_, column);
        return t ? std::string(reinterpret_cast<const char*>(t)) : std::string();
    }
    std::int64_t i64(int column) const { return sqlite3_column_int64(stmt_, column); }
    int i32(int column) const { return sqlite3_column_int(stmt_, column); }
    double f64(int column) const { return sqlite3_column_double(stmt_, column); }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

LibraryTrack readTrack(const Statement& s) {
    LibraryTrack t;
    t.id = s.i64(0);
    t.path = s.str(1);
    t.title = s.str(2);
    t.artist = s.str(3);
    t.album = s.str(4);
    t.albumArtist = s.str(5);
    t.genre = s.str(6);
    t.year = s.i32(7);
    t.trackNumber = s.i32(8);
    t.durationSeconds = s.f64(9);
    t.modifiedAt = s.i64(10);
    t.sizeBytes = s.i64(11);
    t.addedAt = s.i64(12);
    t.lastPlayedAt = s.i64(13);
    t.playCount = s.i32(14);
    t.liked = s.i32(15) != 0;
    t.fingerprint = s.str(16);
    t.available = s.i32(17) != 0;
    return t;
}

// "%" and "_" in user text must not act as wildcards.
std::string likeEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '%' || c == '_' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    return out;
}

// " AND <column> LIKE ?N ESCAPE '\' " for each token; returns the tokens to bind in order.
std::string tokenClause(const char* column, const std::vector<std::string>& tokens, int firstParam) {
    std::string sql;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        sql += std::string(" AND ") + column + " LIKE ?" + std::to_string(firstParam + static_cast<int>(i)) + " ESCAPE '\\'";
    }
    return sql;
}

} // namespace

LibraryDatabase::LibraryDatabase(const std::string& utf8Path) {
    if (sqlite3_open(utf8Path.c_str(), &db_) != SQLITE_OK) {
        sqlite3_close(db_);
        db_ = nullptr;
        return;
    }
    exec("PRAGMA journal_mode=WAL");
    exec("PRAGMA synchronous=NORMAL");
    exec("PRAGMA foreign_keys=ON");
    const bool created = exec(
        "CREATE TABLE IF NOT EXISTS tracks("
        " id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL,"
        " title TEXT NOT NULL DEFAULT '', artist TEXT NOT NULL DEFAULT '', album TEXT NOT NULL DEFAULT '',"
        " album_artist TEXT NOT NULL DEFAULT '', genre TEXT NOT NULL DEFAULT '',"
        " year INTEGER NOT NULL DEFAULT 0, track_no INTEGER NOT NULL DEFAULT 0, duration REAL NOT NULL DEFAULT 0,"
        " mtime INTEGER NOT NULL DEFAULT 0, size INTEGER NOT NULL DEFAULT 0,"
        " added_at INTEGER NOT NULL DEFAULT 0, last_played INTEGER NOT NULL DEFAULT 0,"
        " play_count INTEGER NOT NULL DEFAULT 0, liked INTEGER NOT NULL DEFAULT 0,"
        " search_key TEXT NOT NULL DEFAULT '', title_key TEXT NOT NULL DEFAULT '',"
        " artist_key TEXT NOT NULL DEFAULT '', album_key TEXT NOT NULL DEFAULT '');"
        "CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album);"
        "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist);"
        "CREATE INDEX IF NOT EXISTS idx_tracks_added ON tracks(added_at);"
        "CREATE TABLE IF NOT EXISTS folders(path TEXT PRIMARY KEY);"
        "CREATE TABLE IF NOT EXISTS playlists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, created_at INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS playlist_tracks("
        " playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
        " track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,"
        " position INTEGER NOT NULL, PRIMARY KEY(playlist_id, track_id));"
        "CREATE TABLE IF NOT EXISTS searches(q TEXT PRIMARY KEY, at INTEGER NOT NULL);");
    if (!created || !migrate(utf8Path)) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

// Schema versions, in the SQLite user_version:
//   0  the original tables (path is the identity of a song)
//   1  tracks.fingerprint (identity of the content) and tracks.available (the file was seen by the last scan)
// A database that already holds songs is copied to "<file>.before-v1" first, and the change is one transaction:
// either every step happens or none does.
bool LibraryDatabase::migrate(const std::string& utf8Path) {
    if (schemaVersion() >= 1) {
        return migrateToV2();
    }
    if (utf8Path != ":memory:" && trackCount() > 0) {
        exec("PRAGMA wal_checkpoint(TRUNCATE)");
        std::error_code ec;
        const std::string backup = utf8Path + ".before-v1";
        std::filesystem::copy_file(std::filesystem::path(reinterpret_cast<const char8_t*>(utf8Path.c_str())),
                                   std::filesystem::path(reinterpret_cast<const char8_t*>(backup.c_str())),
                                   std::filesystem::copy_options::overwrite_existing, ec);
        // A backup that could not be made must not stop the app: the transaction below is still atomic.
    }
    if (!exec("BEGIN IMMEDIATE")) {
        return false;
    }
    bool ok = true;
    if (!columnExists("tracks", "fingerprint")) {
        ok = ok && exec("ALTER TABLE tracks ADD COLUMN fingerprint TEXT NOT NULL DEFAULT ''");
    }
    if (!columnExists("tracks", "available")) {
        ok = ok && exec("ALTER TABLE tracks ADD COLUMN available INTEGER NOT NULL DEFAULT 1");
    }
    ok = ok && exec("CREATE INDEX IF NOT EXISTS idx_tracks_fp ON tracks(fingerprint) WHERE fingerprint <> ''");
    ok = ok && exec("PRAGMA user_version = 1");
    if (!exec(ok ? "COMMIT" : "ROLLBACK")) {
        return false;
    }
    return ok && migrateToV2();
}

// Version 2 only adds a table (taste exclusions), so it needs no backup copy.
bool LibraryDatabase::migrateToV2() {
    if (schemaVersion() >= 2) {
        return true;
    }
    if (!exec("BEGIN IMMEDIATE")) {
        return false;
    }
    const bool ok = exec(
                        "CREATE TABLE IF NOT EXISTS taste_exclusions("
                        " kind TEXT NOT NULL, subject TEXT NOT NULL, mode TEXT NOT NULL,"
                        " until INTEGER NOT NULL DEFAULT 0, created_at INTEGER NOT NULL DEFAULT 0,"
                        " PRIMARY KEY(kind, subject))") &&
                    exec("PRAGMA user_version = 2");
    return exec(ok ? "COMMIT" : "ROLLBACK") && ok;
}

bool LibraryDatabase::columnExists(const char* table, const char* column) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("PRAGMA table_info(") + table + ")");
    while (s.row()) {
        if (s.str(1) == column) {
            return true;
        }
    }
    return false;
}

int LibraryDatabase::schemaVersion() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "PRAGMA user_version");
    return s.row() ? s.i32(0) : 0;
}

LibraryDatabase::~LibraryDatabase() {
    if (db_) {
        sqlite3_close(db_);
    }
}

bool LibraryDatabase::exec(const char* sql) {
    return db_ && sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

// ---------------------------------------------------------------- folders

bool LibraryDatabase::addFolder(const std::string& folder) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "INSERT OR IGNORE INTO folders(path) VALUES(?1)");
    s.text(1, folder);
    return s.ok() && s.done();
}

bool LibraryDatabase::removeFolder(const std::string& folder) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    removeTracksNotIn(folder, {});
    Statement s(db_, "DELETE FROM folders WHERE path = ?1");
    s.text(1, folder);
    return s.ok() && s.done();
}

std::vector<std::string> LibraryDatabase::folders() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<std::string> out;
    Statement s(db_, "SELECT path FROM folders ORDER BY path");
    while (s.row()) {
        out.push_back(s.str(0));
    }
    return out;
}

// ---------------------------------------------------------------- tracks

void LibraryDatabase::beginBatch() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (batchDepth_++ == 0) {
        exec("BEGIN");
    }
}

void LibraryDatabase::commitBatch() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (batchDepth_ > 0 && --batchDepth_ == 0) {
        exec("COMMIT");
    }
}

void LibraryDatabase::upsertTrack(const LibraryTrack& t) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_,
                "INSERT INTO tracks(path,title,artist,album,album_artist,genre,year,track_no,duration,mtime,size,added_at,"
                " search_key,title_key,artist_key,album_key,fingerprint,available)"
                " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,1)"
                " ON CONFLICT(path) DO UPDATE SET title=excluded.title, artist=excluded.artist, album=excluded.album,"
                " album_artist=excluded.album_artist, genre=excluded.genre, year=excluded.year, track_no=excluded.track_no,"
                " duration=excluded.duration, mtime=excluded.mtime, size=excluded.size, search_key=excluded.search_key,"
                " title_key=excluded.title_key, artist_key=excluded.artist_key, album_key=excluded.album_key,"
                " fingerprint=CASE WHEN excluded.fingerprint <> '' THEN excluded.fingerprint ELSE tracks.fingerprint END,"
                " available=1");
    const std::string titleKey = foldForSearch(t.title);
    const std::string artistKey = foldForSearch(t.artist);
    const std::string albumKey = foldForSearch(t.album);
    s.text(1, t.path);
    s.text(2, t.title);
    s.text(3, t.artist);
    s.text(4, t.album);
    s.text(5, t.albumArtist);
    s.text(6, t.genre);
    s.integer(7, t.year);
    s.integer(8, t.trackNumber);
    s.real(9, t.durationSeconds);
    s.integer(10, t.modifiedAt);
    s.integer(11, t.sizeBytes);
    s.integer(12, t.addedAt != 0 ? t.addedAt : nowMs());
    s.text(13, titleKey + " " + artistKey + " " + albumKey);
    s.text(14, titleKey);
    s.text(15, artistKey);
    s.text(16, albumKey);
    s.text(17, t.fingerprint);
    s.done();
}

// ---------------------------------------------------------------- taste controls

bool LibraryDatabase::setTasteExclusion(const std::string& kind, const std::string& subject, const std::string& mode,
                                        std::int64_t until, std::int64_t now) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (kind.empty() || subject.empty() || (mode != "exclude" && mode != "snooze" && mode != "not_interested")) {
        return false;
    }
    Statement s(db_,
                "INSERT INTO taste_exclusions(kind,subject,mode,until,created_at) VALUES(?1,?2,?3,?4,?5)"
                " ON CONFLICT(kind,subject) DO UPDATE SET mode=excluded.mode, until=excluded.until");
    s.text(1, kind);
    s.text(2, subject);
    s.text(3, mode);
    s.integer(4, until);
    s.integer(5, now);
    return s.ok() && s.done();
}

bool LibraryDatabase::removeTasteExclusion(const std::string& kind, const std::string& subject) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "DELETE FROM taste_exclusions WHERE kind = ?1 AND subject = ?2");
    s.text(1, kind);
    s.text(2, subject);
    return s.ok() && s.done();
}

std::vector<TasteExclusion> LibraryDatabase::tasteExclusions(std::int64_t now) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    {
        Statement expired(db_, "DELETE FROM taste_exclusions WHERE mode = 'snooze' AND until > 0 AND until <= ?1");
        expired.integer(1, now);
        expired.done();
    }
    std::vector<TasteExclusion> out;
    Statement s(db_, "SELECT kind, subject, mode, until, created_at FROM taste_exclusions ORDER BY created_at DESC, rowid DESC");
    while (s.row()) {
        TasteExclusion e;
        e.kind = s.str(0);
        e.subject = s.str(1);
        e.mode = s.str(2);
        e.until = s.i64(3);
        e.createdAt = s.i64(4);
        out.push_back(std::move(e));
    }
    return out;
}

bool LibraryDatabase::clearListeningHistory() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "UPDATE tracks SET play_count = 0, last_played = 0");
    return s.ok() && s.done();
}

std::optional<LibraryTrack> LibraryDatabase::trackById(std::int64_t id) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks WHERE id = ?1");
    s.integer(1, id);
    if (!s.row()) {
        return std::nullopt;
    }
    return readTrack(s);
}

// ---------------------------------------------------------------- backup and restore

bool LibraryDatabase::backupTo(const std::string& utf8Path) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(reinterpret_cast<const char8_t*>(utf8Path.c_str())), ec);
    const std::string sql = "VACUUM INTO '" + sqlQuote(utf8Path) + "'";
    sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, nullptr);
    return std::filesystem::exists(std::filesystem::path(reinterpret_cast<const char8_t*>(utf8Path.c_str())), ec);
}

bool LibraryDatabase::restoreFrom(const std::string& utf8Path) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    sqlite3* source = nullptr;
    if (sqlite3_open_v2(utf8Path.c_str(), &source, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(source);
        return false;
    }
    // Only a Lyric library is accepted: it must have the tracks table.
    bool looksRight = false;
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(source, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name IN ('tracks','playlists')", -1,
                               &st, nullptr) == SQLITE_OK) {
            looksRight = sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) == 2;
        }
        sqlite3_finalize(st);
    }
    bool ok = false;
    if (looksRight) {
        sqlite3_backup* copy = sqlite3_backup_init(db_, "main", source, "main");
        if (copy != nullptr) {
            ok = sqlite3_backup_step(copy, -1) == SQLITE_DONE;
            sqlite3_backup_finish(copy);
        }
    }
    sqlite3_close(source);
    if (!ok) {
        return false;
    }
    // The file may be of an older version: bring it up to the current one (an older backup is upgraded the
    // same way an old database is).
    return migrate(":memory:");  // ":memory:" only skips the file copy: the database is already open
}

// ---------------------------------------------------------------- identity and availability

std::vector<LibraryTrack> LibraryDatabase::tracksWithFingerprint(const std::string& fingerprint) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<LibraryTrack> out;
    if (fingerprint.empty()) {
        return out;
    }
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks WHERE fingerprint = ?1 ORDER BY id");
    s.text(1, fingerprint);
    while (s.row()) {
        out.push_back(readTrack(s));
    }
    return out;
}

bool LibraryDatabase::setFingerprint(std::int64_t id, const std::string& fingerprint) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "UPDATE tracks SET fingerprint = ?1 WHERE id = ?2");
    s.text(1, fingerprint);
    s.integer(2, id);
    return s.ok() && s.done();
}

bool LibraryDatabase::movePath(std::int64_t id, const std::string& newPath) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement taken(db_, "SELECT id FROM tracks WHERE path = ?1");
    taken.text(1, newPath);
    if (taken.row() && taken.i64(0) != id) {
        return false;
    }
    Statement s(db_, "UPDATE tracks SET path = ?1, available = 1 WHERE id = ?2");
    s.text(1, newPath);
    s.integer(2, id);
    return s.ok() && s.done();
}

int LibraryDatabase::markAvailability(const std::set<std::string>& presentPaths) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<std::pair<std::int64_t, int>> changes;  // id, new value
    int unavailable = 0;
    {
        Statement s(db_, "SELECT id, path, available FROM tracks");
        while (s.row()) {
            const int want = presentPaths.count(s.str(1)) != 0 ? 1 : 0;
            if (want == 0) {
                ++unavailable;
            }
            if (want != s.i32(2)) {
                changes.emplace_back(s.i64(0), want);
            }
        }
    }
    beginBatch();
    for (const auto& [id, value] : changes) {
        Statement u(db_, "UPDATE tracks SET available = ?1 WHERE id = ?2");
        u.integer(1, value);
        u.integer(2, id);
        u.done();
    }
    commitBatch();
    return unavailable;
}

int LibraryDatabase::unavailableCount() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT COUNT(*) FROM tracks WHERE available = 0");
    return s.row() ? s.i32(0) : 0;
}

std::optional<FileStamp> LibraryDatabase::stampFor(const std::string& path) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT mtime,size FROM tracks WHERE path = ?1");
    s.text(1, path);
    if (s.row()) {
        return FileStamp{s.i64(0), s.i64(1)};
    }
    return std::nullopt;
}

std::optional<LibraryTrack> LibraryDatabase::track(const std::string& path) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks WHERE path = ?1");
    s.text(1, path);
    if (s.row()) {
        return readTrack(s);
    }
    return std::nullopt;
}

int LibraryDatabase::trackCount() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT COUNT(*) FROM tracks");
    return s.row() ? s.i32(0) : 0;
}

int LibraryDatabase::removeTracksNotIn(const std::string& folder, const std::set<std::string>& keep) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // Paths under the folder: "<folder>/..." or "<folder>\...".
    const std::string escaped = likeEscape(folder);
    Statement select(db_, "SELECT path FROM tracks WHERE path LIKE ?1 ESCAPE '\\' OR path LIKE ?2 ESCAPE '\\'");
    select.text(1, escaped + "/%");
    select.text(2, escaped + "\\\\%");
    std::vector<std::string> stale;
    while (select.row()) {
        const std::string p = select.str(0);
        if (!keep.count(p)) {
            stale.push_back(p);
        }
    }
    beginBatch();
    for (const std::string& p : stale) {
        Statement del(db_, "DELETE FROM tracks WHERE path = ?1");
        del.text(1, p);
        del.done();
    }
    commitBatch();
    return static_cast<int>(stale.size());
}

// ---------------------------------------------------------------- lists

namespace {

std::vector<LibraryTrack> collectTracks(Statement& s) {
    std::vector<LibraryTrack> out;
    while (s.row()) {
        out.push_back(readTrack(s));
    }
    return out;
}

const char* kAlbumGroup =
    "SELECT album, COALESCE(NULLIF(album_artist,''), artist) AS aa, MAX(year), COUNT(*), MIN(path) FROM tracks "
    "WHERE album <> ''";

} // namespace

std::vector<LibraryTrack> LibraryDatabase::allTracks(int limit, int offset) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns +
                         " FROM tracks ORDER BY artist_key, album_key, track_no, title_key LIMIT ?1 OFFSET ?2");
    s.integer(1, limit);
    s.integer(2, offset);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::recentlyAdded(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks ORDER BY added_at DESC, id DESC LIMIT ?1");
    s.integer(1, limit);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::recentlyPlayed(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns +
                         " FROM tracks WHERE last_played > 0 ORDER BY last_played DESC LIMIT ?1");
    s.integer(1, limit);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::mostPlayed(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns +
                         " FROM tracks WHERE play_count > 0 ORDER BY play_count DESC, last_played DESC LIMIT ?1");
    s.integer(1, limit);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::randomTracks(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks ORDER BY RANDOM() LIMIT ?1");
    s.integer(1, limit);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::likedTracks() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks WHERE liked = 1 ORDER BY title_key");
    return collectTracks(s);
}

int LibraryDatabase::likedCount() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT COUNT(*) FROM tracks WHERE liked = 1");
    return s.row() ? s.i32(0) : 0;
}

std::vector<LibraryTrack> LibraryDatabase::tracksOfAlbum(const std::string& album, const std::string& artist) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns +
                         " FROM tracks WHERE album = ?1 AND COALESCE(NULLIF(album_artist,''), artist) = ?2"
                         " ORDER BY track_no, title_key");
    s.text(1, album);
    s.text(2, artist);
    return collectTracks(s);
}

std::vector<LibraryTrack> LibraryDatabase::tracksOfArtist(const std::string& artist) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT ") + kTrackColumns +
                         " FROM tracks WHERE artist = ?1 ORDER BY album_key, track_no, title_key");
    s.text(1, artist);
    return collectTracks(s);
}

std::vector<LibraryAlbum> LibraryDatabase::albums(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string(kAlbumGroup) + " GROUP BY album, aa ORDER BY MAX(added_at) DESC, album COLLATE NOCASE LIMIT ?1");
    s.integer(1, limit);
    std::vector<LibraryAlbum> out;
    while (s.row()) {
        out.push_back({s.str(0), s.str(1), s.i32(2), s.i32(3), s.str(4)});
    }
    return out;
}

std::vector<LibraryArtist> LibraryDatabase::artists(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT artist, COUNT(*), COUNT(DISTINCT album), MIN(path) FROM tracks WHERE artist <> ''"
                     " GROUP BY artist ORDER BY COUNT(*) DESC, artist COLLATE NOCASE LIMIT ?1");
    s.integer(1, limit);
    std::vector<LibraryArtist> out;
    while (s.row()) {
        out.push_back({s.str(0), s.i32(1), s.i32(2), s.str(3)});
    }
    return out;
}

// ---------------------------------------------------------------- search

LibrarySearchResults LibraryDatabase::search(const std::string& query, int trackLimit, int otherLimit) const {
    LibrarySearchResults results;
    const std::vector<std::string> tokens = searchTokens(query);
    if (tokens.empty()) {
        return results;
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    auto bindTokens = [&](Statement& s, int first) {
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            s.text(first + static_cast<int>(i), "%" + likeEscape(tokens[i]) + "%");
        }
    };

    {   // Songs: best title match first, then the most played.
        Statement s(db_, std::string("SELECT ") + kTrackColumns + " FROM tracks WHERE 1=1" +
                             tokenClause("search_key", tokens, 3) +
                             " ORDER BY (CASE WHEN title_key LIKE ?1 ESCAPE '\\' THEN 0 ELSE 1 END), play_count DESC, title_key"
                             " LIMIT ?2");
        s.text(1, likeEscape(tokens.front()) + "%");
        s.integer(2, trackLimit);
        bindTokens(s, 3);
        results.tracks = collectTracks(s);
    }
    {   // Artists
        Statement s(db_, "SELECT artist, COUNT(*), COUNT(DISTINCT album), MIN(path) FROM tracks WHERE artist <> ''" +
                             tokenClause("artist_key", tokens, 2) +
                             " GROUP BY artist ORDER BY COUNT(*) DESC LIMIT ?1");
        s.integer(1, otherLimit);
        bindTokens(s, 2);
        while (s.row()) {
            results.artists.push_back({s.str(0), s.i32(1), s.i32(2), s.str(3)});
        }
    }
    {   // Albums
        Statement s(db_, std::string(kAlbumGroup) + tokenClause("album_key", tokens, 2) +
                             " GROUP BY album, aa ORDER BY COUNT(*) DESC LIMIT ?1");
        s.integer(1, otherLimit);
        bindTokens(s, 2);
        while (s.row()) {
            results.albums.push_back({s.str(0), s.str(1), s.i32(2), s.i32(3), s.str(4)});
        }
    }
    return results;
}

// ---------------------------------------------------------------- plays, likes

void LibraryDatabase::recordPlay(const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "UPDATE tracks SET play_count = play_count + 1, last_played = ?1 WHERE path = ?2");
    s.integer(1, nowMs());
    s.text(2, path);
    s.done();
}

void LibraryDatabase::setLiked(const std::string& path, bool liked) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "UPDATE tracks SET liked = ?1 WHERE path = ?2");
    s.integer(1, liked ? 1 : 0);
    s.text(2, path);
    s.done();
}

// ---------------------------------------------------------------- playlists

std::int64_t LibraryDatabase::createPlaylist(const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "INSERT INTO playlists(name, created_at) VALUES(?1, ?2)");
    s.text(1, name);
    s.integer(2, nowMs());
    return s.ok() && s.done() ? sqlite3_last_insert_rowid(db_) : 0;
}

bool LibraryDatabase::renamePlaylist(std::int64_t id, const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "UPDATE playlists SET name = ?1 WHERE id = ?2");
    s.text(1, name);
    s.integer(2, id);
    return s.ok() && s.done() && sqlite3_changes(db_) > 0;
}

bool LibraryDatabase::deletePlaylist(std::int64_t id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "DELETE FROM playlists WHERE id = ?1");
    s.integer(1, id);
    return s.ok() && s.done() && sqlite3_changes(db_) > 0;
}

std::vector<LibraryPlaylist> LibraryDatabase::playlists() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_,
                "SELECT p.id, p.name, COUNT(pt.track_id),"
                " COALESCE((SELECT t.path FROM playlist_tracks x JOIN tracks t ON t.id = x.track_id"
                "           WHERE x.playlist_id = p.id ORDER BY x.position LIMIT 1), '')"
                " FROM playlists p LEFT JOIN playlist_tracks pt ON pt.playlist_id = p.id"
                " GROUP BY p.id ORDER BY p.created_at, p.id");
    std::vector<LibraryPlaylist> out;
    while (s.row()) {
        out.push_back({s.i64(0), s.str(1), s.i32(2), s.str(3)});
    }
    return out;
}

bool LibraryDatabase::addToPlaylist(std::int64_t id, const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_,
                "INSERT OR IGNORE INTO playlist_tracks(playlist_id, track_id, position)"
                " SELECT ?1, t.id, COALESCE((SELECT MAX(position) + 1 FROM playlist_tracks WHERE playlist_id = ?1), 0)"
                " FROM tracks t WHERE t.path = ?2");
    s.integer(1, id);
    s.text(2, path);
    return s.ok() && s.done() && sqlite3_changes(db_) > 0;
}

bool LibraryDatabase::removeFromPlaylist(std::int64_t id, const std::string& path) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "DELETE FROM playlist_tracks WHERE playlist_id = ?1 AND track_id = (SELECT id FROM tracks WHERE path = ?2)");
    s.integer(1, id);
    s.text(2, path);
    return s.ok() && s.done() && sqlite3_changes(db_) > 0;
}

bool LibraryDatabase::reorderPlaylist(std::int64_t id, const std::vector<std::string>& orderedPaths) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The new order must name exactly the songs the playlist has now (each once): a stale or damaged request
    // from the UI must never drop or add songs.
    std::map<std::string, std::int64_t> members;  // path -> track id
    {
        Statement s(db_, "SELECT t.path, t.id FROM playlist_tracks pt JOIN tracks t ON t.id = pt.track_id WHERE pt.playlist_id = ?1");
        s.integer(1, id);
        while (s.row()) {
            members[s.str(0)] = s.i64(1);
        }
    }
    if (members.size() != orderedPaths.size()) {
        return false;
    }
    std::set<std::string> seen;
    for (const std::string& path : orderedPaths) {
        if (members.count(path) == 0 || !seen.insert(path).second) {
            return false;
        }
    }
    beginBatch();
    for (std::size_t i = 0; i < orderedPaths.size(); ++i) {
        Statement u(db_, "UPDATE playlist_tracks SET position = ?1 WHERE playlist_id = ?2 AND track_id = ?3");
        u.integer(1, static_cast<std::int64_t>(i));
        u.integer(2, id);
        u.integer(3, members[orderedPaths[i]]);
        u.done();
    }
    commitBatch();
    return true;
}

std::vector<LibraryTrack> LibraryDatabase::playlistTracks(std::int64_t id) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, std::string("SELECT t.id,t.path,t.title,t.artist,t.album,t.album_artist,t.genre,t.year,t.track_no,"
                                 "t.duration,t.mtime,t.size,t.added_at,t.last_played,t.play_count,t.liked,t.fingerprint,t.available "
                                 "FROM playlist_tracks pt JOIN tracks t ON t.id = pt.track_id "
                                 "WHERE pt.playlist_id = ?1 ORDER BY pt.position"));
    s.integer(1, id);
    return collectTracks(s);
}

// ---------------------------------------------------------------- search history

void LibraryDatabase::recordSearch(const std::string& query) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "INSERT INTO searches(q, at) VALUES(?1, ?2) ON CONFLICT(q) DO UPDATE SET at = excluded.at");
    s.text(1, query);
    s.integer(2, nowMs());
    s.done();
}

std::vector<std::string> LibraryDatabase::recentSearches(int limit) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Statement s(db_, "SELECT q FROM searches ORDER BY at DESC LIMIT ?1");
    s.integer(1, limit);
    std::vector<std::string> out;
    while (s.row()) {
        out.push_back(s.str(0));
    }
    return out;
}

void LibraryDatabase::clearSearches() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    exec("DELETE FROM searches");
}

} // namespace lyric::core
