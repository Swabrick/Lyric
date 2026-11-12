#pragma once

#include "Lyric/core/DuplicateResolver.hpp"
#include "Lyric/core/ListeningEvent.hpp"
#include "Lyric/core/RecordingIdentity.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace lyric::core {

/// Pulse's memory, in a SQLite file of its own: the recordings it has identified (and which uploads belong to them),
/// every listening event, and what it has shown (so a card is not shown again and again). Profiles are NOT stored:
/// they are derived from the events whenever they are needed, so changing how taste is computed needs no migration.
///
/// The schema is versioned (PRAGMA user_version). Opening a file made by a newer Lyric is refused rather than
/// damaged; opening an older one makes a copy ("<file>.bak-vN") before it is migrated. clearListeningData() and
/// clearAll() give the listener full control over what is kept.
class PulseStore {
public:
    static constexpr int kSchemaVersion = 1;

    PulseStore() = default;
    ~PulseStore();
    PulseStore(const PulseStore&) = delete;
    PulseStore& operator=(const PulseStore&) = delete;

    /// Opens (creating, migrating) the database; ":memory:" gives a throw-away one for tests.
    bool open(const std::string& path, std::string* error = nullptr);
    void close();
    bool isOpen() const { return db_ != nullptr; }
    int schemaVersion() const;

    // ---- recordings ----
    void saveRecording(const RecordingIdentity& identity, const SourceRef& source);
    std::optional<RecordingIdentity> recording(const std::string& canonicalId) const;
    std::string canonicalOf(const SourceRef& source) const;
    std::size_t recordingCount() const;

    // ---- listening events ----
    void addEvent(const ListeningEvent& event);
    /// Events at or after `since`, oldest first; `limit` 0 = all.
    std::vector<ListeningEvent> events(std::int64_t since = 0, std::size_t limit = 0) const;
    std::size_t eventCount() const;

    // ---- what was shown ----
    void addExposure(const std::string& canonicalId, const std::string& surface, std::int64_t when);
    struct Exposure {
        int count = 0;
        std::int64_t last = 0;
    };
    Exposure exposure(const std::string& canonicalId, std::int64_t since) const;

    // ---- the listener's control ----
    void clearListeningData();   ///< events and exposures (recordings stay: they are only identities)
    void clearAll();

private:
    bool exec(const char* sql) const;
    bool migrate(int from, const std::string& path, std::string* error);

    sqlite3* db_ = nullptr;
    mutable std::mutex mutex_;
};

} // namespace lyric::core
