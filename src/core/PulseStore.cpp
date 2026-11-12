#include "Lyric/core/PulseStore.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <filesystem>
#include <sstream>

namespace lyric::core {

namespace {

struct Stmt {
    sqlite3_stmt* s = nullptr;
    Stmt(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &s, nullptr); }
    ~Stmt() { if (s) sqlite3_finalize(s); }
    bool ok() const { return s != nullptr; }
    void text(int i, const std::string& v) { sqlite3_bind_text(s, i, v.c_str(), static_cast<int>(v.size()), SQLITE_TRANSIENT); }
    void i64(int i, std::int64_t v) { sqlite3_bind_int64(s, i, v); }
    void f64(int i, double v) { sqlite3_bind_double(s, i, v); }
    std::string col(int i) const {
        const unsigned char* t = sqlite3_column_text(s, i);
        return t ? reinterpret_cast<const char*>(t) : std::string();
    }
};

std::string joinNames(const std::vector<std::string>& names) {
    std::string out;
    for (const std::string& n : names) { if (!out.empty()) out += '\x1f'; out += n; }
    return out;
}
std::vector<std::string> splitNames(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) { if (c == '\x1f') { out.push_back(cur); cur.clear(); } else cur += c; }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

} // namespace

PulseStore::~PulseStore() { close(); }

void PulseStore::close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) { sqlite3_close(db_); db_ = nullptr; }
}

bool PulseStore::exec(const char* sql) const {
    return db_ && sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

int PulseStore::schemaVersion() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    Stmt st(db_, "PRAGMA user_version");
    return st.ok() && sqlite3_step(st.s) == SQLITE_ROW ? sqlite3_column_int(st.s, 0) : 0;
}

bool PulseStore::open(const std::string& path, std::string* error) {
    close();
    std::lock_guard<std::mutex> lock(mutex_);
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    };
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) return fail("cannot open " + path);
    sqlite3_busy_timeout(db_, 3000);
    exec("PRAGMA journal_mode=WAL");
    exec("PRAGMA foreign_keys=ON");

    int version = 0;
    {
        Stmt st(db_, "PRAGMA user_version");
        if (st.ok() && sqlite3_step(st.s) == SQLITE_ROW) version = sqlite3_column_int(st.s, 0);
    }
    if (version > kSchemaVersion) {
        // Made by a newer Lyric: do not touch it.
        return fail("the Pulse database is from a newer version of Lyric (schema " + std::to_string(version) + ")");
    }
    if (version > 0 && version < kSchemaVersion && path != ":memory:") {
        std::error_code ec;
        std::filesystem::copy_file(path, path + ".bak-v" + std::to_string(version), std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return fail("could not back up the database before updating it");
    }
    if (version < kSchemaVersion && !migrate(version, path, error)) return fail(error && !error->empty() ? *error : "migration failed");
    return true;
}

bool PulseStore::migrate(int from, const std::string&, std::string* error) {
    // One step per schema version, each in a transaction; a failure leaves the file at the last good version.
    if (from < 1) {
        const char* sql =
            "BEGIN;"
            "CREATE TABLE IF NOT EXISTS canonical_tracks("
            " canonical_id TEXT PRIMARY KEY, work_id TEXT NOT NULL, title TEXT NOT NULL, artist TEXT NOT NULL, album TEXT NOT NULL,"
            " version TEXT NOT NULL, featured TEXT NOT NULL, isrc TEXT NOT NULL, duration_ms INTEGER NOT NULL, confidence REAL NOT NULL);"
            "CREATE INDEX IF NOT EXISTS idx_tracks_work ON canonical_tracks(work_id);"
            "CREATE TABLE IF NOT EXISTS track_sources("
            " provider TEXT NOT NULL, item_id TEXT NOT NULL, canonical_id TEXT NOT NULL, PRIMARY KEY(provider, item_id));"
            "CREATE INDEX IF NOT EXISTS idx_sources_canonical ON track_sources(canonical_id);"
            "CREATE TABLE IF NOT EXISTS listening_events("
            " event_id TEXT PRIMARY KEY, canonical_id TEXT NOT NULL, source_id TEXT NOT NULL, type TEXT NOT NULL, ts INTEGER NOT NULL,"
            " fraction REAL NOT NULL, listened_ms INTEGER NOT NULL, context TEXT NOT NULL, session_id TEXT NOT NULL,"
            " artist TEXT NOT NULL, genre TEXT NOT NULL, mood TEXT NOT NULL, energy REAL NOT NULL, bpm REAL NOT NULL);"
            "CREATE INDEX IF NOT EXISTS idx_events_ts ON listening_events(ts);"
            "CREATE INDEX IF NOT EXISTS idx_events_track ON listening_events(canonical_id);"
            "CREATE TABLE IF NOT EXISTS exposures("
            " id INTEGER PRIMARY KEY AUTOINCREMENT, canonical_id TEXT NOT NULL, surface TEXT NOT NULL, ts INTEGER NOT NULL);"
            "CREATE INDEX IF NOT EXISTS idx_exposures_track ON exposures(canonical_id, ts);"
            "PRAGMA user_version=1;"
            "COMMIT;";
        char* message = nullptr;
        if (sqlite3_exec(db_, sql, nullptr, nullptr, &message) != SQLITE_OK) {
            if (error) *error = message ? message : "schema creation failed";
            if (message) sqlite3_free(message);
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
    }
    return true;
}

void PulseStore::saveRecording(const RecordingIdentity& id, const SourceRef& source) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_ || !id.valid()) return;
    {
        Stmt st(db_, "INSERT INTO canonical_tracks(canonical_id,work_id,title,artist,album,version,featured,isrc,duration_ms,confidence)"
                     " VALUES(?,?,?,?,?,?,?,?,?,?)"
                     " ON CONFLICT(canonical_id) DO UPDATE SET album=excluded.album, isrc=CASE WHEN excluded.isrc<>'' THEN excluded.isrc ELSE isrc END,"
                     " duration_ms=CASE WHEN duration_ms=0 THEN excluded.duration_ms ELSE duration_ms END,"
                     " confidence=MAX(confidence, excluded.confidence)");
        if (!st.ok()) return;
        st.text(1, id.canonicalId); st.text(2, id.workId); st.text(3, id.normalizedTitle); st.text(4, id.normalizedArtist);
        st.text(5, id.normalizedAlbum); st.text(6, id.versionLabel); st.text(7, joinNames(id.featuredArtists)); st.text(8, id.isrc);
        st.i64(9, id.durationMs); st.f64(10, id.identityConfidence);
        sqlite3_step(st.s);
    }
    if (!source.itemId.empty()) {
        Stmt st(db_, "INSERT INTO track_sources(provider,item_id,canonical_id) VALUES(?,?,?)"
                     " ON CONFLICT(provider,item_id) DO UPDATE SET canonical_id=excluded.canonical_id");
        if (!st.ok()) return;
        st.text(1, source.provider); st.text(2, source.itemId); st.text(3, id.canonicalId);
        sqlite3_step(st.s);
    }
}

std::optional<RecordingIdentity> PulseStore::recording(const std::string& canonicalId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    Stmt st(db_, "SELECT work_id,title,artist,album,version,featured,isrc,duration_ms,confidence FROM canonical_tracks WHERE canonical_id=?");
    if (!st.ok()) return std::nullopt;
    st.text(1, canonicalId);
    if (sqlite3_step(st.s) != SQLITE_ROW) return std::nullopt;
    RecordingIdentity id;
    id.canonicalId = canonicalId;
    id.workId = st.col(0); id.normalizedTitle = st.col(1); id.normalizedArtist = st.col(2); id.normalizedAlbum = st.col(3);
    id.versionLabel = st.col(4); id.featuredArtists = splitNames(st.col(5)); id.isrc = st.col(6);
    id.durationMs = sqlite3_column_int64(st.s, 7); id.identityConfidence = sqlite3_column_double(st.s, 8);
    return id;
}

std::string PulseStore::canonicalOf(const SourceRef& source) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return {};
    Stmt st(db_, "SELECT canonical_id FROM track_sources WHERE provider=? AND item_id=?");
    if (!st.ok()) return {};
    st.text(1, source.provider); st.text(2, source.itemId);
    return sqlite3_step(st.s) == SQLITE_ROW ? st.col(0) : std::string();
}

std::size_t PulseStore::recordingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    Stmt st(db_, "SELECT COUNT(*) FROM canonical_tracks");
    return st.ok() && sqlite3_step(st.s) == SQLITE_ROW ? static_cast<std::size_t>(sqlite3_column_int64(st.s, 0)) : 0;
}

void PulseStore::addEvent(const ListeningEvent& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return;
    Stmt st(db_, "INSERT OR REPLACE INTO listening_events(event_id,canonical_id,source_id,type,ts,fraction,listened_ms,context,session_id,artist,genre,mood,energy,bpm)"
                 " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    if (!st.ok()) return;
    std::string eventId = e.eventId;
    if (eventId.empty()) eventId = e.canonicalTrackId + "@" + std::to_string(e.timestamp) + ":" + eventTypeName(e.type);
    st.text(1, eventId); st.text(2, e.canonicalTrackId); st.text(3, e.sourceId); st.text(4, eventTypeName(e.type));
    st.i64(5, e.timestamp); st.f64(6, e.listenedFraction); st.i64(7, e.listenedMs); st.text(8, e.context); st.text(9, e.sessionId);
    st.text(10, e.artist); st.text(11, e.genre); st.text(12, e.mood); st.f64(13, e.energy); st.f64(14, e.bpm);
    sqlite3_step(st.s);
}

std::vector<ListeningEvent> PulseStore::events(std::int64_t since, std::size_t limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ListeningEvent> out;
    if (!db_) return out;
    std::string sql = "SELECT event_id,canonical_id,source_id,type,ts,fraction,listened_ms,context,session_id,artist,genre,mood,energy,bpm"
                      " FROM listening_events WHERE ts>=? ORDER BY ts ASC, rowid ASC";
    if (limit > 0) sql = "SELECT * FROM (SELECT event_id,canonical_id,source_id,type,ts,fraction,listened_ms,context,session_id,artist,genre,mood,energy,bpm"
                         " FROM listening_events WHERE ts>=? ORDER BY ts DESC, rowid DESC LIMIT " + std::to_string(limit) + ") ORDER BY ts ASC";
    Stmt st(db_, sql.c_str());
    if (!st.ok()) return out;
    st.i64(1, since);
    while (sqlite3_step(st.s) == SQLITE_ROW) {
        ListeningEvent e;
        e.eventId = st.col(0); e.canonicalTrackId = st.col(1); e.sourceId = st.col(2);
        e.type = eventTypeFromName(st.col(3)).value_or(ListeningEventType::Started);
        e.timestamp = sqlite3_column_int64(st.s, 4); e.listenedFraction = sqlite3_column_double(st.s, 5);
        e.listenedMs = sqlite3_column_int64(st.s, 6); e.context = st.col(7); e.sessionId = st.col(8);
        e.artist = st.col(9); e.genre = st.col(10); e.mood = st.col(11);
        e.energy = sqlite3_column_double(st.s, 12); e.bpm = sqlite3_column_double(st.s, 13);
        out.push_back(std::move(e));
    }
    return out;
}

std::size_t PulseStore::eventCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    Stmt st(db_, "SELECT COUNT(*) FROM listening_events");
    return st.ok() && sqlite3_step(st.s) == SQLITE_ROW ? static_cast<std::size_t>(sqlite3_column_int64(st.s, 0)) : 0;
}

void PulseStore::addExposure(const std::string& canonicalId, const std::string& surface, std::int64_t when) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return;
    Stmt st(db_, "INSERT INTO exposures(canonical_id,surface,ts) VALUES(?,?,?)");
    if (!st.ok()) return;
    st.text(1, canonicalId); st.text(2, surface); st.i64(3, when);
    sqlite3_step(st.s);
}

PulseStore::Exposure PulseStore::exposure(const std::string& canonicalId, std::int64_t since) const {
    std::lock_guard<std::mutex> lock(mutex_);
    Exposure out;
    if (!db_) return out;
    Stmt st(db_, "SELECT COUNT(*), COALESCE(MAX(ts),0) FROM exposures WHERE canonical_id=? AND ts>=?");
    if (!st.ok()) return out;
    st.text(1, canonicalId); st.i64(2, since);
    if (sqlite3_step(st.s) == SQLITE_ROW) { out.count = sqlite3_column_int(st.s, 0); out.last = sqlite3_column_int64(st.s, 1); }
    return out;
}

void PulseStore::clearListeningData() {
    std::lock_guard<std::mutex> lock(mutex_);
    exec("DELETE FROM listening_events");
    exec("DELETE FROM exposures");
}

void PulseStore::clearAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    exec("DELETE FROM listening_events");
    exec("DELETE FROM exposures");
    exec("DELETE FROM track_sources");
    exec("DELETE FROM canonical_tracks");
}

} // namespace lyric::core
