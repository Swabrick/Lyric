#include "Lyric/core/SqliteTransaction.hpp"

#include <gtest/gtest.h>

using namespace lyric::core;

namespace {
struct Db {
    sqlite3* db = nullptr;
    Db() { sqlite3_open(":memory:", &db); sqlite3_exec(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT NOT NULL)", nullptr, nullptr, nullptr); }
    ~Db() { sqlite3_close(db); }
    int rows() const {
        sqlite3_stmt* s = nullptr;
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM t", -1, &s, nullptr);
        sqlite3_step(s);
        const int n = sqlite3_column_int(s, 0);
        sqlite3_finalize(s);
        return n;
    }
    int exec(const char* sql) const { const int rc = sqlite3_exec(db, sql, nullptr, nullptr, nullptr); noteSqliteResult(rc); return rc; }
};
}  // namespace

TEST(SqliteTransactionTest, EverythingThatWorkedIsCommitted) {
    Db d;
    {
        SqliteTransaction tx(d.db);
        d.exec("INSERT INTO t(name) VALUES ('a')");
        d.exec("INSERT INTO t(name) VALUES ('b')");
        EXPECT_TRUE(tx.ok());
    }
    EXPECT_EQ(d.rows(), 2);
}

TEST(SqliteTransactionTest, OneFailedStatementRollsEverythingBack) {
    Db d;
    d.exec("INSERT INTO t(name) VALUES ('before')");
    {
        SqliteTransaction tx(d.db);
        d.exec("INSERT INTO t(name) VALUES ('a')");
        EXPECT_NE(d.exec("INSERT INTO t(name) VALUES (NULL)"), SQLITE_OK);  // violates NOT NULL
        d.exec("INSERT INTO t(name) VALUES ('c')");
        EXPECT_FALSE(tx.ok());
    }
    EXPECT_EQ(d.rows(), 1) << "a half-finished rewrite is never kept";
}

TEST(SqliteTransactionTest, TheNextTransactionIsNotPunishedForAnEarlierFailure) {
    Db d;
    { SqliteTransaction tx(d.db); d.exec("INSERT INTO t(name) VALUES (NULL)"); }
    EXPECT_EQ(d.rows(), 0);
    { SqliteTransaction tx(d.db); d.exec("INSERT INTO t(name) VALUES ('ok')"); }
    EXPECT_EQ(d.rows(), 1);
}

TEST(SqliteTransactionTest, AFailedBeginCommitsNothingAndDoesNotCrash) {
    Db d;
    sqlite3_exec(d.db, "BEGIN", nullptr, nullptr, nullptr);  // already inside a transaction: BEGIN fails
    {
        SqliteTransaction tx(d.db);
        EXPECT_FALSE(tx.ok());
    }
    sqlite3_exec(d.db, "ROLLBACK", nullptr, nullptr, nullptr);
    EXPECT_EQ(d.rows(), 0);
}
