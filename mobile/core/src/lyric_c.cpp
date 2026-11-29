#include "lyric_c.h"

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/LibraryDatabase.hpp"
#include "library_scan.hpp"

#include <sys/stat.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct lyric_engine {
    lyric::core::AudioEngine engine;
    bool prepared = false;

    // The last error. The text is guarded by errorMutex; the code can be read without the lock.
    std::mutex errorMutex;
    std::string lastError;
    std::atomic<int32_t> errorCode{0};

    // The engine opens a file on another thread, so a bad file is only noticed later. A request is "waiting"
    // from lyric_play_uri until the requested file becomes the audible track (the snapshot's trackPath is
    // that path). If the engine finishes while the audible track is still some other file (or none), the
    // requested file never played. requestedPath is guarded by errorMutex.
    std::atomic<bool> playRequested{false};
    std::string requestedPath;

    // The song library. Opened once, before any scan or query (lyric_library_open).
    std::unique_ptr<lyric::core::LibraryDatabase> library;
    std::atomic<int> scanProcessed{0};
    std::atomic<int> scanTotal{0};
    std::atomic<bool> scanRunning{false};
    std::atomic<bool> scanCancel{false};
};

namespace {

using lyric::core::TransportSnapshot;

void setError(lyric_engine* e, int32_t code, const std::string& message) {
    std::lock_guard<std::mutex> lock(e->errorMutex);
    e->lastError = message;
    e->errorCode = code;
}

void clearError(lyric_engine* e) {
    std::lock_guard<std::mutex> lock(e->errorMutex);
    e->lastError.clear();
    e->errorCode = 0;
}

int32_t fail(lyric_engine* e, int32_t code, const std::string& message) {
    if (e != nullptr) {
        setError(e, code, message);
    }
    return code;
}

// Empty when a plain file path can be opened for reading, otherwise the reason it cannot.
// Addresses with a scheme ("content://...") are opened through the stream registry, not checked here.
std::string checkReadable(const char* path) {
    const char* scheme = std::strstr(path, "://");
    if (scheme != nullptr && scheme != path) {
        return {};
    }
    struct stat st {};
    if (stat(path, &st) != 0) {
        return std::string("cannot open the file: ") + std::strerror(errno);
    }
    if (!S_ISREG(st.st_mode)) {
        return "cannot open the file: not a regular file";
    }
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return std::string("cannot open the file: ") + std::strerror(errno);
    }
    std::fclose(f);
    return {};
}

// The state as the C interface reports it. Also notices a request that never became audible and records it
// as LYRIC_ERR_DECODE, so lyric_get_error_code and lyric_last_error agree with the state.
int32_t currentState(lyric_engine* engine) {
    const TransportSnapshot snap = engine->engine.snapshot();
    switch (snap.state) {
        case TransportSnapshot::State::Playing: return LYRIC_STATE_PLAYING;
        case TransportSnapshot::State::Paused: return LYRIC_STATE_PAUSED;
        case TransportSnapshot::State::Finished: {
            std::lock_guard<std::mutex> lock(engine->errorMutex);
            const bool neverPlayed = engine->playRequested.load() && snap.trackPath != engine->requestedPath;
            if (!neverPlayed) {
                return LYRIC_STATE_FINISHED;
            }
            if (engine->errorCode.load() == 0) {
                engine->lastError = "this file could not be played (damaged or not a supported format)";
                engine->errorCode = LYRIC_ERR_DECODE;
            }
            return LYRIC_STATE_ERROR;
        }
        default: return LYRIC_STATE_IDLE;
    }
}

}  // namespace

extern "C" {

int32_t lyric_abi_version(void) {
    return LYRIC_ABI_VERSION;
}

lyric_engine* lyric_create(void) {
    try {
        auto* e = new lyric_engine();
        e->prepared = e->engine.prepare(48000.0, 2);
        if (!e->prepared) {
            e->lastError = "audio engine could not be prepared";
        }
        return e;
    } catch (...) {
        return nullptr;
    }
}

void lyric_destroy(lyric_engine* engine) {
    try {
        delete engine;  // the engine's destructor stops playback
    } catch (...) {
    }
}

int32_t lyric_play_uri(lyric_engine* engine, const char* path_utf8) {
    if (engine == nullptr || path_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->prepared) {
        return fail(engine, LYRIC_ERR_PREPARE, "engine is not prepared");
    }
    try {
        clearError(engine);
        engine->playRequested = false;

        const std::string problem = checkReadable(path_utf8);
        if (!problem.empty()) {
            return fail(engine, LYRIC_ERR_OPEN, problem);  // the current song, if any, keeps playing
        }

        {
            std::lock_guard<std::mutex> lock(engine->errorMutex);
            engine->requestedPath = path_utf8;
        }
        if (!engine->engine.playNow(path_utf8)) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
        engine->playRequested = true;
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

void lyric_pause(lyric_engine* engine) {
    if (engine != nullptr) {
        try { engine->engine.pause(); } catch (...) {}
    }
}

void lyric_resume(lyric_engine* engine) {
    if (engine != nullptr) {
        try { engine->engine.resume(); } catch (...) {}
    }
}

void lyric_stop(lyric_engine* engine) {
    if (engine != nullptr) {
        try {
            engine->playRequested = false;
            clearError(engine);
            engine->engine.stop();
        } catch (...) {}
    }
}

int32_t lyric_seek_ms(lyric_engine* engine, int64_t position_ms) {
    if (engine == nullptr || position_ms < 0) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        return engine->engine.seek(static_cast<double>(position_ms) / 1000.0)
                   ? LYRIC_OK
                   : fail(engine, LYRIC_ERR_START, "engine is not running");
    } catch (...) {
        return LYRIC_ERR_INTERNAL;
    }
}

int32_t lyric_get_state(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_STATE_IDLE;
    }
    try {
        return currentState(engine);
    } catch (...) {
        return LYRIC_STATE_IDLE;
    }
}

int64_t lyric_get_position_ms(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return static_cast<int64_t>(engine->engine.snapshot().positionSeconds * 1000.0);
    } catch (...) {
        return 0;
    }
}

int64_t lyric_get_duration_ms(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return static_cast<int64_t>(engine->engine.snapshot().durationSeconds * 1000.0);
    } catch (...) {
        return 0;
    }
}

uint64_t lyric_get_starvations(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return engine->engine.telemetry().engineStarvations;
    } catch (...) {
        return 0;
    }
}

int32_t lyric_get_error_code(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        currentState(engine);  // notices a file that never became audible
    } catch (...) {
    }
    return engine->errorCode.load();
}

const char* lyric_last_error(lyric_engine* engine) {
    if (engine == nullptr) {
        return "no engine";
    }
    // A copy per calling thread, so two threads reading the text never see it change under them.
    thread_local std::string copy;
    try {
        std::lock_guard<std::mutex> lock(engine->errorMutex);
        copy = engine->lastError;
    } catch (...) {
        copy.clear();
    }
    return copy.c_str();
}

// ---------------------------------------------------------------- library

int32_t lyric_library_open(lyric_engine* engine, const char* db_path_utf8) {
    if (engine == nullptr || db_path_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        if (engine->library) {
            return LYRIC_OK;
        }
        auto db = std::make_unique<lyric::core::LibraryDatabase>(db_path_utf8);
        if (!db->isOpen()) {
            return fail(engine, LYRIC_ERR_OPEN, "the library database could not be opened");
        }
        engine->library = std::move(db);
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

int32_t lyric_library_count(lyric_engine* engine) {
    if (engine == nullptr || !engine->library) {
        return -1;
    }
    try {
        return engine->library->trackCount();
    } catch (...) {
        return -1;
    }
}

int32_t lyric_library_scan(lyric_engine* engine, const char* const* paths, const int64_t* sizes,
                           const int64_t* mtimes, int32_t count, lyric_scan_result* out) {
    if (engine == nullptr || out == nullptr || count < 0 ||
        (count > 0 && (paths == nullptr || sizes == nullptr || mtimes == nullptr))) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->library) {
        return fail(engine, LYRIC_ERR_OPEN, "the library is not open");
    }
    if (engine->scanRunning.exchange(true)) {
        return LYRIC_ERR_BUSY;
    }
    int32_t code = LYRIC_OK;
    try {
        engine->scanCancel = false;
        engine->scanProcessed = 0;
        engine->scanTotal = count;

        std::vector<lyric_mobile::ScanEntry> entries;
        entries.reserve(static_cast<std::size_t>(count));
        for (int32_t i = 0; i < count; ++i) {
            if (paths[i] == nullptr) {
                continue;
            }
            entries.push_back({paths[i], sizes[i], mtimes[i]});
        }
        const lyric_mobile::ScanSummary r =
            lyric_mobile::scanEntries(*engine->library, entries, engine->scanProcessed, engine->scanCancel);
        out->added = r.added;
        out->updated = r.updated;
        out->unchanged = r.unchanged;
        out->failed = r.failed;
        out->missing = r.missing;
        out->cancelled = r.cancelled ? 1 : 0;
    } catch (const std::exception& ex) {
        code = fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        code = fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
    engine->scanRunning = false;
    return code;
}

void lyric_library_scan_cancel(lyric_engine* engine) {
    if (engine != nullptr) {
        engine->scanCancel = true;
    }
}

int32_t lyric_library_scan_processed(lyric_engine* engine) {
    return engine != nullptr ? engine->scanProcessed.load() : 0;
}

int32_t lyric_library_scan_total(lyric_engine* engine) {
    return engine != nullptr ? engine->scanTotal.load() : 0;
}

int32_t lyric_library_scan_running(lyric_engine* engine) {
    return engine != nullptr && engine->scanRunning.load() ? 1 : 0;
}

char* lyric_library_page_json(lyric_engine* engine, int32_t offset, int32_t limit) {
    if (engine == nullptr || !engine->library) {
        return nullptr;
    }
    try {
        const std::string json = lyric_mobile::tracksPageJson(*engine->library, offset, limit);
        char* copy = static_cast<char*>(std::malloc(json.size() + 1));
        if (copy == nullptr) {
            return nullptr;
        }
        std::memcpy(copy, json.c_str(), json.size() + 1);
        return copy;
    } catch (...) {
        return nullptr;
    }
}

void lyric_string_free(char* text) {
    std::free(text);
}

// ---------------------------------------------------------------- sound

void lyric_set_volume(lyric_engine* engine, float volume) {
    if (engine != nullptr) {
        try { engine->engine.setVolume(volume); } catch (...) {}
    }
}

}  // extern "C"
