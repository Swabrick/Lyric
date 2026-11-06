#pragma once

#include <sqlite3.h>

namespace lyric::core {

/// How many SQL statements have failed on this thread so far. Statement wrappers add to it; a transaction compares
/// it before and after to know whether everything inside it worked.
inline int& sqliteFailureCounter() {
    thread_local int failures = 0;
    return failures;
}

/// Records one failed statement (anything but "row" or "done").
inline void noteSqliteResult(int resultCode) {
    if (resultCode != SQLITE_OK && resultCode != SQLITE_ROW && resultCode != SQLITE_DONE) {
        ++sqliteFailureCounter();
    }
}

/// A transaction that is committed only if every statement inside it worked, and rolled back otherwise, so a
/// failure half way never leaves a half-rewritten table behind. If BEGIN itself fails nothing is committed.
class SqliteTransaction {
public:
    explicit SqliteTransaction(sqlite3* db) : db_(db) {
        began_ = sqlite3_exec(db_, "BEGIN", nullptr, nullptr, nullptr) == SQLITE_OK;
        failuresAtStart_ = sqliteFailureCounter();
        if (!began_) ++sqliteFailureCounter();
    }
    ~SqliteTransaction() {
        if (!began_) return;
        if (sqliteFailureCounter() != failuresAtStart_) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            return;
        }
        if (sqlite3_exec(db_, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            ++sqliteFailureCounter();
        }
    }
    SqliteTransaction(const SqliteTransaction&) = delete;
    SqliteTransaction& operator=(const SqliteTransaction&) = delete;

    /// True if nothing has failed since the transaction began.
    bool ok() const { return began_ && sqliteFailureCounter() == failuresAtStart_; }

private:
    sqlite3* db_;
    bool began_ = false;
    int failuresAtStart_ = 0;
};

} // namespace lyric::core
