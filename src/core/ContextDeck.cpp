#include "Lyric/core/ContextDeck.hpp"
#include "Lyric/core/SqliteTransaction.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace lyric::core {

namespace {

constexpr int kUnplayed = 0;
constexpr int kPending = 1;
constexpr int kPlayed = 2;

/// RAII wrapper for a prepared statement.
class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        const int rc = sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr);
        if (rc != SQLITE_OK) {
            noteSqliteResult(rc);  // a failed statement makes the enclosing transaction roll back
            stmt_ = nullptr;
        }
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    bool ok() const { return stmt_ != nullptr; }
    void reset() {
        if (stmt_) {
            sqlite3_reset(stmt_);
            sqlite3_clear_bindings(stmt_);
        }
    }
    void text(int index, const std::string& value) {
        sqlite3_bind_text(stmt_, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    }
    void integer(int index, int value) { sqlite3_bind_int(stmt_, index, value); }
    void real(int index, double value) { sqlite3_bind_double(stmt_, index, value); }
    bool step() {
        if (!stmt_) return false;
        const int rc = sqlite3_step(stmt_);
        noteSqliteResult(rc);
        return rc == SQLITE_ROW;
    }
    void run() {
        if (stmt_) {
            noteSqliteResult(sqlite3_step(stmt_));
        }
    }
    std::string columnText(int index) const {
        const auto* t = sqlite3_column_text(stmt_, index);
        return t ? std::string(reinterpret_cast<const char*>(t)) : std::string();
    }
    int columnInt(int index) const { return sqlite3_column_int(stmt_, index); }
    double columnReal(int index) const { return sqlite3_column_double(stmt_, index); }
    bool columnIsNull(int index) const { return sqlite3_column_type(stmt_, index) == SQLITE_NULL; }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

/// Groups many statements into one transaction (a rewrite of a 20k deck takes
/// milliseconds instead of minutes).
using Transaction = SqliteTransaction;  // commits only if every statement worked, else rolls back

} // namespace

ContextDeck::ContextDeck(const std::string& dbPath, std::uint64_t seed) {
    std::random_device device;
    rng_.seed(seed != 0 ? seed : (static_cast<std::uint64_t>(device()) << 32) ^ device());
    if (sqlite3_open(dbPath.c_str(), &db_) != SQLITE_OK) {
        sqlite3_close(db_);
        db_ = nullptr;
        return;
    }
    sqlite3_busy_timeout(db_, 2000);
    exec("PRAGMA journal_mode=WAL");
    exec("PRAGMA synchronous=NORMAL");
    // pos orders a state's members: draw order for unplayed/pending, play order for played.
    exec("CREATE TABLE IF NOT EXISTS deck("
         " context TEXT NOT NULL, path TEXT NOT NULL, state INTEGER NOT NULL, pos REAL NOT NULL,"
         " PRIMARY KEY(context, path))");
    exec("CREATE INDEX IF NOT EXISTS deck_order ON deck(context, state, pos)");
}

ContextDeck::~ContextDeck() {
    if (db_) {
        sqlite3_close(db_);
    }
}

bool ContextDeck::exec(const char* sql) const {
    return db_ && sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

std::size_t ContextDeck::count(const std::string& context, int state) const {
    if (!db_) {
        return 0;
    }
    Statement q(db_, "SELECT COUNT(*) FROM deck WHERE context=?1 AND state=?2");
    q.text(1, context);
    q.integer(2, state);
    return q.step() ? static_cast<std::size_t>(q.columnInt(0)) : 0;
}

std::vector<std::string> ContextDeck::paths(const std::string& context, int state) const {
    std::vector<std::string> out;
    if (!db_) {
        return out;
    }
    Statement q(db_, "SELECT path FROM deck WHERE context=?1 AND state=?2 ORDER BY pos");
    q.text(1, context);
    q.integer(2, state);
    while (q.step()) {
        out.push_back(q.columnText(0));
    }
    return out;
}

std::size_t ContextDeck::unplayedCount(const std::string& context) const { return count(context, kUnplayed); }
std::size_t ContextDeck::pendingCount(const std::string& context) const { return count(context, kPending); }
std::size_t ContextDeck::playedCount(const std::string& context) const { return count(context, kPlayed); }
std::vector<std::string> ContextDeck::unplayed(const std::string& context) const { return paths(context, kUnplayed); }

void ContextDeck::rewriteAsUnplayed(const std::string& context, std::vector<std::string> members) {
    // Fisher-Yates (walking down from the end, swapping with a random earlier slot).
    for (std::size_t i = members.size(); i > 1; --i) {
        std::uniform_int_distribution<std::size_t> pick(0, i - 1);
        std::swap(members[i - 1], members[pick(rng_)]);
    }
    Transaction tx(db_);
    {
        Statement del(db_, "DELETE FROM deck WHERE context=?1");
        del.text(1, context);
        del.run();
    }
    Statement ins(db_, "INSERT INTO deck(context, path, state, pos) VALUES(?1, ?2, 0, ?3)");
    for (std::size_t i = 0; i < members.size(); ++i) {
        ins.reset();
        ins.text(1, context);
        ins.text(2, members[i]);
        ins.real(3, static_cast<double>(i));
        ins.run();
    }
}

std::size_t ContextDeck::sync(const std::string& context, const std::vector<std::string>& members) {
    if (!db_) {
        return 0;
    }
    // De-duplicate the incoming members, keeping first occurrences.
    std::vector<std::string> wanted;
    wanted.reserve(members.size());
    std::unordered_set<std::string> wantedSet;
    for (const std::string& m : members) {
        if (wantedSet.insert(m).second) {
            wanted.push_back(m);
        }
    }

    std::unordered_set<std::string> known;
    {
        Statement q(db_, "SELECT path FROM deck WHERE context=?1");
        q.text(1, context);
        while (q.step()) {
            known.insert(q.columnText(0));
        }
    }
    if (known.empty()) {
        rewriteAsUnplayed(context, wanted);
        return wanted.size();
    }

    Transaction tx(db_);
    for (const std::string& path : known) {
        if (wantedSet.find(path) == wantedSet.end()) {
            Statement del(db_, "DELETE FROM deck WHERE context=?1 AND path=?2");
            del.text(1, context);
            del.text(2, path);
            del.run();
        }
    }

    std::size_t added = 0;
    // Draw positions are spread over [lowest, highest + 1) of the unplayed deck,
    // which puts a new track in a uniformly random slot between the others.
    double low = 0.0;
    double high = 1.0;
    {
        Statement range(db_, "SELECT MIN(pos), MAX(pos) FROM deck WHERE context=?1 AND state=0");
        range.text(1, context);
        if (range.step() && !range.columnIsNull(0)) {
            low = range.columnReal(0);
            high = range.columnReal(1) + 1.0;
        }
    }
    for (const std::string& path : wanted) {
        if (known.find(path) != known.end()) {
            continue;
        }
        std::uniform_real_distribution<double> where(low, high);
        Statement ins(db_, "INSERT INTO deck(context, path, state, pos) VALUES(?1, ?2, 0, ?3)");
        ins.text(1, context);
        ins.text(2, path);
        ins.real(3, where(rng_));
        ins.run();
        ++added;
    }
    return added;
}

std::optional<std::string> ContextDeck::draw(const std::string& context, bool reshuffleWhenEmpty) {
    if (!db_) {
        return std::nullopt;
    }
    auto takeFront = [&]() -> std::optional<std::string> {
        Statement q(db_, "SELECT path, pos FROM deck WHERE context=?1 AND state=0 ORDER BY pos LIMIT 1");
        q.text(1, context);
        if (!q.step()) {
            return std::nullopt;
        }
        const std::string path = q.columnText(0);
        // Pending tracks are kept in draw order: after every other pending one.
        double next = 0.0;
        {
            Statement m(db_, "SELECT MAX(pos) FROM deck WHERE context=?1 AND state=1");
            m.text(1, context);
            if (m.step() && !m.columnIsNull(0)) {
                next = m.columnReal(0) + 1.0;
            }
        }
        Statement up(db_, "UPDATE deck SET state=1, pos=?3 WHERE context=?1 AND path=?2");
        up.text(1, context);
        up.text(2, path);
        up.real(3, next);
        up.run();
        return path;
    };

    if (auto first = takeFront()) {
        return first;
    }
    if (!reshuffleWhenEmpty || pendingCount(context) > 0) {
        return std::nullopt;  // never start a new cycle while tracks of this one are still queued
    }
    std::vector<std::string> everyone = paths(context, kPlayed);
    if (everyone.empty()) {
        return std::nullopt;
    }
    const std::string lastHeard = everyone.back();
    rewriteAsUnplayed(context, everyone);
    // The track heard last must not open the next cycle (unless it is alone).
    std::vector<std::string> order = paths(context, kUnplayed);
    if (order.size() > 1 && order.front() == lastHeard) {
        std::uniform_int_distribution<std::size_t> pick(1, order.size() - 1);
        std::swap(order[0], order[pick(rng_)]);
        Transaction tx(db_);
        for (std::size_t i = 0; i < order.size(); ++i) {
            Statement up(db_, "UPDATE deck SET pos=?3 WHERE context=?1 AND path=?2");
            up.text(1, context);
            up.text(2, order[i]);
            up.real(3, static_cast<double>(i));
            up.run();
        }
    }
    return takeFront();
}

void ContextDeck::confirm(const std::string& context, const std::string& path) {
    if (!db_) {
        return;
    }
    double next = 0.0;
    {
        Statement m(db_, "SELECT MAX(pos) FROM deck WHERE context=?1 AND state=2");
        m.text(1, context);
        if (m.step() && !m.columnIsNull(0)) {
            next = m.columnReal(0) + 1.0;
        }
    }
    Statement up(db_, "UPDATE deck SET state=2, pos=?3 WHERE context=?1 AND path=?2 AND state<>2");
    up.text(1, context);
    up.text(2, path);
    up.real(3, next);
    up.run();
}

void ContextDeck::rollbackPending(const std::string& context) {
    if (!db_) {
        return;
    }
    const std::vector<std::string> pending = paths(context, kPending);
    if (pending.empty()) {
        return;
    }
    double front = 0.0;
    {
        Statement m(db_, "SELECT MIN(pos) FROM deck WHERE context=?1 AND state=0");
        m.text(1, context);
        if (m.step() && !m.columnIsNull(0)) {
            front = m.columnReal(0);
        }
    }
    Transaction tx(db_);
    // Put them before the current front, in their original draw order.
    for (std::size_t i = 0; i < pending.size(); ++i) {
        Statement up(db_, "UPDATE deck SET state=0, pos=?3 WHERE context=?1 AND path=?2");
        up.text(1, context);
        up.text(2, pending[i]);
        up.real(3, front - static_cast<double>(pending.size() - i));
        up.run();
    }
}

void ContextDeck::resetHistory(const std::string& context) {
    if (!db_) {
        return;
    }
    std::vector<std::string> everyone;
    for (int state : {kUnplayed, kPending, kPlayed}) {
        const auto part = paths(context, state);
        everyone.insert(everyone.end(), part.begin(), part.end());
    }
    if (!everyone.empty()) {
        rewriteAsUnplayed(context, std::move(everyone));
    }
}

} // namespace lyric::core
