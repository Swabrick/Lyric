#include "lyric_c.h"

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/LibraryDatabase.hpp"
#include "Lyric/core/Lyrics.hpp"
#include "Lyric/core/MediaMetadata.hpp"
#include "library_scan.hpp"
#include "backup.hpp"
#include "json_min.hpp"
#include "library_rpc.hpp"
#include "queue_controller.hpp"
#include "sound_rpc.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace lyric_mobile {

// Lets the queue controller drive the real audio engine.
class EnginePlaybackAdapter final : public IPlayback {
public:
    explicit EnginePlaybackAdapter(lyric::core::AudioEngine& engine) : engine_(engine) {}
    PlaybackView snapshot() const override {
        const lyric::core::TransportSnapshot snap = engine_.snapshot();
        PlaybackView v;
        switch (snap.state) {
            case lyric::core::TransportSnapshot::State::Playing: v.state = PlaybackView::State::Playing; break;
            case lyric::core::TransportSnapshot::State::Paused: v.state = PlaybackView::State::Paused; break;
            case lyric::core::TransportSnapshot::State::Finished: v.state = PlaybackView::State::Finished; break;
            default: v.state = PlaybackView::State::Idle; break;
        }
        v.trackPath = snap.trackPath;
        v.trackSerial = snap.trackSerial;
        v.positionSeconds = snap.positionSeconds;
        v.durationSeconds = snap.durationSeconds;
        return v;
    }
    std::vector<std::string> upcomingPaths() const override { return engine_.upcomingPaths(); }
    std::vector<std::string> queuedPaths() const override { return engine_.queuedPaths(); }
    void enqueue(const std::string& path) override { engine_.enqueue(path); }
    void clearQueue() override { engine_.clearQueue(); }
    bool playOrder(const std::vector<std::string>& order) override { return engine_.playOrder(order); }
    bool skipToNext() override { return engine_.skipToNext(); }
    bool isRunning() const override { return engine_.isRunning(); }
    bool seek(double seconds) override { return engine_.seek(seconds); }
    void insertQueued(std::size_t index, const std::string& path) override { engine_.insertQueued(index, path); }
    bool removeQueued(std::size_t index) override { return engine_.removeQueued(index); }
    void pause() override { engine_.pause(); }
    void setVolume(float linearGain) override { engine_.setVolume(linearGain); }
    float volume() const override { return engine_.volume(); }

private:
    lyric::core::AudioEngine& engine_;
};

}  // namespace lyric_mobile

namespace lyric_mobile {

// Applies sound requests to the real engine.
class EngineSoundTarget final : public ISoundTarget {
public:
    explicit EngineSoundTarget(lyric::core::AudioEngine& engine) : engine_(engine) {}
    void setEqBand(int band, double gainDb) override { engine_.setEqBandGain(band, gainDb); }
    void setCrossfeed(int preset) override {
        if (preset <= 0) {
            engine_.setBs2bEnabled(false);
            return;
        }
        engine_.setBs2bPreset(preset == 1   ? lyric::core::BS2B::Preset::Weak
                              : preset == 2 ? lyric::core::BS2B::Preset::Normal
                                            : lyric::core::BS2B::Preset::Strong);
        engine_.setBs2bEnabled(true);
    }
    void setLoudness(const std::string& mode) override {
        lyric::core::LoudnessSettings settings = engine_.loudnessSettings();
        settings.mode = mode == "off"      ? lyric::core::LoudnessMode::Off
                        : mode == "strong" ? lyric::core::LoudnessMode::Strong
                        : mode == "night"  ? lyric::core::LoudnessMode::Night
                                           : lyric::core::LoudnessMode::Balanced;
        engine_.setLoudnessSettings(settings);
    }
    void setCrossfadeSeconds(double seconds) override { engine_.setCrossfadeDuration(seconds); }
    void setMono(bool on) override { engine_.setMonoOutput(on); }
    void setGapless(bool on) override { engine_.setGaplessEnabled(on); }

private:
    lyric::core::AudioEngine& engine_;
};

}  // namespace lyric_mobile

struct lyric_engine {
    lyric::core::AudioEngine engine;
    bool prepared = false;

    // The last error. The text is guarded by errorMutex; the code can be read without the lock.
    std::mutex errorMutex;
    std::string lastError;
    std::atomic<int32_t> errorCode{0};

    // What plays next, the shuffle deck and the history. Always present (an in-memory deck until
    // lyric_queue_open gives it a file); it runs its own worker thread that keeps the engine's queue filled.
    lyric_mobile::EnginePlaybackAdapter playback{engine};
    lyric_mobile::EngineSoundTarget sound{engine};
    std::unique_ptr<lyric_mobile::QueueController> queue;

    // The library row of the audible song, so the status calls (polled every 40 ms at times) do not query the
    // database each time. Cleared when a scan finishes.
    // Private session: while on, nothing is learned from what plays (no play counts, no recently played).
    std::atomic<bool> privateSession{false};

    std::mutex trackCacheMutex;
    std::string cachedPath;
    std::optional<lyric::core::LibraryTrack> cachedTrack;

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

// A malloc'd copy of the text, for the caller to release with lyric_string_free.
char* copyToMalloc(const std::string& text) {
    char* copy = static_cast<char*>(std::malloc(text.size() + 1));
    if (copy != nullptr) {
        std::memcpy(copy, text.c_str(), text.size() + 1);
    }
    return copy;
}

// True if the engine's own decoder can open the file and produce audio from it. This is the same code that
// playback uses, so a file that passes here will start; one that fails would have been skipped by the engine.
// It stops after the first block of samples, so it costs a file open and one packet, not a whole decode.
bool canDecode(const std::string& path) {
    lyric::core::AudioDecoder decoder;
    lyric::core::AudioDecoder::StreamInfo info;
    bool gotSamples = false;
    const bool opened = decoder.decode(
        path, info, [&gotSamples](const float*, int sampleCount) { gotSamples = gotSamples || sampleCount > 0; },
        [&gotSamples] { return !gotSamples; });
    return opened && gotSamples;
}

constexpr const char* kCannotDecode = "this file could not be played (damaged or not a supported format)";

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
            if (!engine->queue->neverAudible()) {
                return LYRIC_STATE_FINISHED;
            }
            std::lock_guard<std::mutex> lock(engine->errorMutex);
            if (engine->errorCode.load() == 0) {
                engine->lastError = kCannotDecode;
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
        e->queue = std::make_unique<lyric_mobile::QueueController>(
            e->playback, std::make_unique<lyric::core::ContextDeck>(":memory:"));
        e->queue->startWorker();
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

        const std::string problem = checkReadable(path_utf8);
        if (!problem.empty()) {
            return fail(engine, LYRIC_ERR_OPEN, problem);  // the current song, if any, keeps playing
        }

        if (!canDecode(path_utf8)) {
            return fail(engine, LYRIC_ERR_DECODE, kCannotDecode);  // the current song, if any, keeps playing
        }

        // One song, in order, whatever the shuffle setting is (the setting itself is not changed).
        if (!engine->queue->playContext(std::string("file:") + path_utf8, {path_utf8}, 0, false)) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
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
            clearError(engine);
            engine->engine.stop();
            engine->queue->noteStopped();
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

// ---------------------------------------------------------------- queue

// The library's paths in library order, and the row of `startPath` in them (-1 if absent or empty).
static std::vector<std::string> libraryPaths(lyric_engine* engine, const char* startPath, int& startIndex) {
    const auto tracks = engine->library->allTracks(1000000, 0);
    std::vector<std::string> paths;
    paths.reserve(tracks.size());
    startIndex = -1;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        paths.push_back(tracks[i].path);
        if (startIndex < 0 && startPath != nullptr && tracks[i].path == startPath) {
            startIndex = static_cast<int>(i);
        }
    }
    return paths;
}

int32_t lyric_play_library(lyric_engine* engine, const char* start_path_utf8) {
    if (engine == nullptr || start_path_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->prepared) {
        return fail(engine, LYRIC_ERR_PREPARE, "engine is not prepared");
    }
    if (!engine->library) {
        return fail(engine, LYRIC_ERR_OPEN, "the library is not open");
    }
    try {
        clearError(engine);

        const std::string problem = checkReadable(start_path_utf8);
        if (!problem.empty()) {
            return fail(engine, LYRIC_ERR_OPEN, problem);  // the current song, if any, keeps playing
        }

        if (!canDecode(start_path_utf8)) {
            return fail(engine, LYRIC_ERR_DECODE, kCannotDecode);  // the current song, if any, keeps playing
        }

        int start = -1;
        std::vector<std::string> paths = libraryPaths(engine, start_path_utf8, start);
        if (start < 0) {
            return fail(engine, LYRIC_ERR_ARGUMENT, "that song is not in the library");
        }
        // The shuffle setting decides: shuffled, the chosen song plays first and a random draw follows.
        if (!engine->queue->playContext("library", std::move(paths), start)) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

int32_t lyric_shuffle_all(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->prepared) {
        return fail(engine, LYRIC_ERR_PREPARE, "engine is not prepared");
    }
    if (!engine->library) {
        return fail(engine, LYRIC_ERR_OPEN, "the library is not open");
    }
    try {
        clearError(engine);
        int start = -1;
        std::vector<std::string> paths = libraryPaths(engine, nullptr, start);
        if (paths.empty()) {
            return fail(engine, LYRIC_ERR_ARGUMENT, "the library is empty");
        }
        // Shuffle becomes the setting; the first song is a random draw (a song that cannot be played is skipped
        // by the engine, which carries on with the rest of the queue).
        if (!engine->queue->playContext("library", std::move(paths), -1, true, true)) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

int32_t lyric_next(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        return engine->queue->next() ? LYRIC_OK : fail(engine, LYRIC_ERR_START, "nothing is playing");
    } catch (...) {
        return LYRIC_ERR_INTERNAL;
    }
}

int32_t lyric_previous(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        return engine->queue->previous() ? LYRIC_OK : fail(engine, LYRIC_ERR_START, "nothing is playing");
    } catch (...) {
        return LYRIC_ERR_INTERNAL;
    }
}

int32_t lyric_queue_open(lyric_engine* engine, const char* shuffle_db_path_utf8) {
    if (engine == nullptr || shuffle_db_path_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        auto deck = std::make_unique<lyric::core::ContextDeck>(shuffle_db_path_utf8);
        if (!deck->isOpen()) {
            return fail(engine, LYRIC_ERR_OPEN, "the shuffle database could not be opened");
        }
        // Refused while a context is running (the in-memory deck stays); that is not an error for the caller.
        engine->queue->useDeck(std::move(deck));
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

void lyric_set_shuffle(lyric_engine* engine, int32_t on) {
    if (engine != nullptr) {
        try { engine->queue->setShuffle(on != 0); } catch (...) {}
    }
}

int32_t lyric_get_shuffle(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try { return engine->queue->shuffle() ? 1 : 0; } catch (...) { return 0; }
}

void lyric_set_repeat(lyric_engine* engine, int32_t mode) {
    if (engine != nullptr) {
        try {
            engine->queue->setRepeat(mode == 2   ? lyric::core::RepeatMode::One
                                     : mode == 1 ? lyric::core::RepeatMode::All
                                                 : lyric::core::RepeatMode::Off);
        } catch (...) {}
    }
}

int32_t lyric_get_repeat(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        const auto mode = engine->queue->repeat();
        return mode == lyric::core::RepeatMode::One ? 2 : mode == lyric::core::RepeatMode::All ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

char* lyric_current_track_json(lyric_engine* engine) {
    if (engine == nullptr) {
        return nullptr;
    }
    try {
        const lyric_mobile::QueueInfo info = engine->queue->info();  // also notices a song change
        const TransportSnapshot snap = engine->engine.snapshot();
        std::optional<lyric::core::LibraryTrack> track;
        if (!snap.trackPath.empty() && engine->library) {
            std::lock_guard<std::mutex> lock(engine->trackCacheMutex);
            if (engine->cachedPath != snap.trackPath) {
                engine->cachedTrack = engine->library->track(snap.trackPath);
                engine->cachedPath = snap.trackPath;
            }
            track = engine->cachedTrack;
        }
        return copyToMalloc(lyric_mobile::currentTrackJson(snap.trackPath, track, snap.durationSeconds, info));
    } catch (...) {
        return nullptr;
    }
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
        // Every new song that becomes audible counts as a play (Home's "Recently played" and "Most played").
        engine->queue->setOnTrackStarted([engine](const std::string& path) {
            if (engine->library && !engine->privateSession.load()) {
                engine->library->recordPlay(path);
            }
        });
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
        out->updated = r.updated + r.moved;  // a moved file is a changed file as far as the app shows
        out->unchanged = r.unchanged;
        out->failed = r.failed;
        out->missing = r.missing;
        out->cancelled = r.cancelled ? 1 : 0;
    } catch (const std::exception& ex) {
        code = fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        code = fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
    {
        std::lock_guard<std::mutex> lock(engine->trackCacheMutex);
        engine->cachedPath.clear();
        engine->cachedTrack.reset();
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
        return copyToMalloc(lyric_mobile::tracksPageJson(*engine->library, offset, limit));
    } catch (...) {
        return nullptr;
    }
}

// ---------------------------------------------------------------- library as JSON, contexts, queue edits

char* lyric_lib_call(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return nullptr;
    }
    try {
        if (!engine->library) {
            return copyToMalloc("{\"ok\":false,\"error\":\"the library is not open\"}");
        }
        const std::string answer = lyric_mobile::libraryCall(*engine->library, request_json_utf8);
        {
            // A like or a rescan may have changed the row of the audible song: read it again next time.
            std::lock_guard<std::mutex> lock(engine->trackCacheMutex);
            engine->cachedPath.clear();
            engine->cachedTrack.reset();
        }
        return copyToMalloc(answer);
    } catch (...) {
        return nullptr;
    }
}

namespace {

// The songs of a context named by a request, in order, plus its deck key. False (with `error`) when the
// context is unknown or empty.
bool resolveContext(lyric_engine* engine, const lyric_mobile::Json& req, std::string& key,
                    std::vector<std::string>& paths, std::string& error) {
    const std::string kind = req.str("kind");
    std::vector<lyric::core::LibraryTrack> tracks;
    if (kind == "library") {
        key = "library";
        tracks = engine->library->allTracks(1000000, 0);
        if (req.str("sort") == "title") {
            lyric_mobile::sortTracksByTitle(tracks);  // the order of the Songs list the user tapped in
        }
    } else if (kind == "album") {
        key = "album:" + req.str("artist") + '\x1f' + req.str("album");
        tracks = engine->library->tracksOfAlbum(req.str("album"), req.str("artist"));
    } else if (kind == "artist") {
        key = "artist:" + req.str("artist");
        tracks = engine->library->tracksOfArtist(req.str("artist"));
    } else if (kind == "playlist") {
        key = "playlist:" + std::to_string(req.integer("id"));
        tracks = engine->library->playlistTracks(req.integer("id"));
    } else if (kind == "liked") {
        key = "liked";
        tracks = engine->library->likedTracks();
    } else if (kind == "paths") {
        key = "list";
        paths = req.strings("paths");
        if (paths.empty()) {
            error = "there is nothing to play";
            return false;
        }
        return true;
    } else {
        error = "unknown kind of context: " + kind;
        return false;
    }
    paths.reserve(tracks.size());
    for (auto& t : tracks) {
        if (t.available) {  // a song that is not on this phone cannot play; it stays in the lists, dimmed
            paths.push_back(std::move(t.path));
        }
    }
    if (paths.empty()) {
        error = "there is nothing to play";
        return false;
    }
    return true;
}

}  // namespace

int32_t lyric_play_context(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->prepared) {
        return fail(engine, LYRIC_ERR_PREPARE, "engine is not prepared");
    }
    if (!engine->library) {
        return fail(engine, LYRIC_ERR_OPEN, "the library is not open");
    }
    try {
        clearError(engine);
        const auto req = lyric_mobile::parseJson(request_json_utf8);
        if (!req || req->type != lyric_mobile::Json::Type::Object) {
            return fail(engine, LYRIC_ERR_ARGUMENT, "the request is not a JSON object");
        }
        std::string key, error;
        std::vector<std::string> paths;
        if (!resolveContext(engine, *req, key, paths, error)) {
            return fail(engine, LYRIC_ERR_ARGUMENT, error);
        }

        // The song to start at ("" = the controller chooses: the first in order, or a random draw when shuffled).
        const std::string start = req->str("start");
        int startIndex = -1;
        if (!start.empty()) {
            for (std::size_t i = 0; i < paths.size(); ++i) {
                if (paths[i] == start) {
                    startIndex = static_cast<int>(i);
                    break;
                }
            }
            if (startIndex < 0) {
                return fail(engine, LYRIC_ERR_ARGUMENT, "that song is not in this list");
            }
            const std::string problem = checkReadable(start.c_str());
            if (!problem.empty()) {
                return fail(engine, LYRIC_ERR_OPEN, problem);  // the current song, if any, keeps playing
            }
            if (!canDecode(start.c_str())) {
                return fail(engine, LYRIC_ERR_DECODE, kCannotDecode);
            }
        }

        // shuffle: -1 keep the setting, 0 in order, 1 shuffled. 0 and 1 also become the setting.
        const std::int64_t shuffle = req->integer("shuffle", -1);
        std::optional<bool> force;
        if (shuffle >= 0) {
            force = shuffle != 0;
        }
        if (!engine->queue->playContext(key, std::move(paths), startIndex, force, force.has_value())) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

char* lyric_queue_call(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return nullptr;
    }
    try {
        const auto req = lyric_mobile::parseJson(request_json_utf8);
        if (!req || req->type != lyric_mobile::Json::Type::Object) {
            return copyToMalloc("{\"ok\":false,\"error\":\"the request is not a JSON object\"}");
        }
        const std::string op = req->str("op");
        const std::string path = req->str("path");
        const auto index = static_cast<std::size_t>(std::max<std::int64_t>(0, req->integer("index", 0)));

        if (op == "play_next" && !path.empty()) {
            engine->queue->playNext(path);
            return copyToMalloc("{\"ok\":true}");
        }
        if (op == "add" && !path.empty()) {
            engine->queue->addToQueue(path);
            return copyToMalloc("{\"ok\":true}");
        }
        if (op == "remove") {
            return copyToMalloc(engine->queue->removeUpcoming(index) ? "{\"ok\":true}"
                                                                      : "{\"ok\":false,\"error\":\"that song cannot be removed\"}");
        }
        if (op == "jump") {
            return copyToMalloc(engine->queue->jumpToUpcoming(index) ? "{\"ok\":true}"
                                                                      : "{\"ok\":false,\"error\":\"could not jump to that song\"}");
        }
        if (op == "list") {
            const lyric_mobile::QueueInfo info = engine->queue->info();
            const auto upcoming = engine->queue->upcoming();
            std::string out = "{\"ok\":true,\"upcoming\":[";
            const std::size_t shown = std::min<std::size_t>(upcoming.size(), 100);
            for (std::size_t i = 0; i < shown; ++i) {
                if (i > 0) {
                    out += ',';
                }
                out += engine->library ? lyric_mobile::trackJsonForPath(*engine->library, upcoming[i])
                                       : std::string("{\"path\":\"\"}");
            }
            out += "],\"contextKey\":";
            lyric_mobile::jsonQuote(out, info.contextKey);
            out += std::string(",\"shuffle\":") + (info.shuffle ? "true" : "false") + "}";
            return copyToMalloc(out);
        }
        return copyToMalloc("{\"ok\":false,\"error\":\"unknown operation\"}");
    } catch (...) {
        return nullptr;
    }
}

void lyric_set_private_session(lyric_engine* engine, int32_t on) {
    if (engine != nullptr) {
        engine->privateSession.store(on != 0);
    }
}

int32_t lyric_get_private_session(lyric_engine* engine) {
    return engine != nullptr && engine->privateSession.load() ? 1 : 0;
}

char* lyric_backup_call(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return nullptr;
    }
    try {
        if (!engine->library) {
            return copyToMalloc("{\"ok\":false,\"error\":\"the library is not open\"}");
        }
        const std::string answer = lyric_mobile::backupCall(*engine->library, request_json_utf8);
        {
            std::lock_guard<std::mutex> lock(engine->trackCacheMutex);  // a restore changes every row
            engine->cachedPath.clear();
            engine->cachedTrack.reset();
        }
        return copyToMalloc(answer);
    } catch (...) {
        return nullptr;
    }
}

char* lyric_sound_call(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return nullptr;
    }
    try {
        return copyToMalloc(lyric_mobile::soundCall(engine->sound, request_json_utf8));
    } catch (...) {
        return nullptr;
    }
}

char* lyric_sleep_call(lyric_engine* engine, const char* request_json_utf8) {
    if (engine == nullptr || request_json_utf8 == nullptr) {
        return nullptr;
    }
    try {
        const auto req = lyric_mobile::parseJson(request_json_utf8);
        if (!req || req->type != lyric_mobile::Json::Type::Object) {
            return copyToMalloc("{\"ok\":false,\"error\":\"the request is not a JSON object\"}");
        }
        const std::string op = req->str("op");
        const auto seconds = std::chrono::seconds(std::max<std::int64_t>(0, req->integer("seconds", 0)));
        if (op == "set") {
            engine->queue->setSleepTimer(seconds);
        } else if (op == "end_of_song") {
            engine->queue->sleepAtEndOfSong();
        } else if (op == "cancel") {
            engine->queue->cancelSleep();
        } else if (op == "extend") {
            engine->queue->extendSleep(seconds);
        } else if (op != "get") {
            return copyToMalloc("{\"ok\":false,\"error\":\"unknown operation\"}");
        }
        const lyric_mobile::SleepState s = engine->queue->sleepState();
        std::string out = std::string("{\"ok\":true,\"active\":") + (s.active ? "true" : "false") +
                          ",\"endOfSong\":" + (s.endOfSong ? "true" : "false") +
                          ",\"remainingSeconds\":" + std::to_string(static_cast<std::int64_t>(std::llround(s.remainingSeconds))) + "}";
        return copyToMalloc(out);
    } catch (...) {
        return nullptr;
    }
}

char* lyric_lyrics_json(lyric_engine* engine, const char* path_utf8) {
    if (engine == nullptr || path_utf8 == nullptr) {
        return nullptr;
    }
    try {
        const std::string path = path_utf8;
        std::string embedded;
        if (const auto meta = lyric::core::readMetadata(path)) {
            embedded = meta->embeddedLyrics;
        }
        const auto lyrics = lyric::core::loadLyricsForTrack(path, embedded);
        // Which source won: a .lrc next to the song comes first, otherwise the text inside the file's tags.
        std::string sidecar = path;
        const std::size_t dot = sidecar.find_last_of('.');
        const std::size_t slash = sidecar.find_last_of('/');
        sidecar = (dot != std::string::npos && (slash == std::string::npos || dot > slash) ? sidecar.substr(0, dot) : sidecar) + ".lrc";
        const bool fromFile = std::filesystem::exists(sidecar);
        return copyToMalloc(lyric_mobile::lyricsJson(lyrics, fromFile ? "file" : "tags"));
    } catch (...) {
        return nullptr;
    }
}

namespace {

std::string readWholeFile(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return {};
    }
    std::string text;
    char buffer[4096];
    std::size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) {
        text.append(buffer, n);
    }
    std::fclose(f);
    return text;
}

}  // namespace

int32_t lyric_resume_saved(lyric_engine* engine, const char* state_file_utf8, const char* sound_file_utf8) {
    if (engine == nullptr || state_file_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        // The sound first, so the music starts the way the user left it (the app is not running to apply it).
        if (sound_file_utf8 != nullptr) {
            const auto sound = lyric_mobile::parseJson(readWholeFile(sound_file_utf8));
            if (sound && sound->type == lyric_mobile::Json::Type::Object) {
                const std::string request = sound->str("request");
                if (!request.empty()) {
                    lyric_mobile::soundCall(engine->sound, request);
                }
            }
        }
        const auto state = lyric_mobile::parseJson(readWholeFile(state_file_utf8));
        if (!state || state->type != lyric_mobile::Json::Type::Object) {
            return fail(engine, LYRIC_ERR_ARGUMENT, "nothing is remembered to resume");
        }
        const lyric_mobile::Json* track = state->find("track");
        const std::string path = track != nullptr ? track->str("path") : "";
        std::string request = state->str("resumeRequest");
        if (path.empty()) {
            return fail(engine, LYRIC_ERR_ARGUMENT, "nothing is remembered to resume");
        }
        engine->queue->setRepeat(state->integer("repeat") == 2   ? lyric::core::RepeatMode::One
                                 : state->integer("repeat") == 1 ? lyric::core::RepeatMode::All
                                                                 : lyric::core::RepeatMode::Off);
        engine->queue->setShuffle(state->flag("shuffle"));

        int32_t code = request.empty() ? LYRIC_ERR_ARGUMENT : lyric_play_context(engine, request.c_str());
        if (code != LYRIC_OK) {
            // The remembered list is gone (a deleted playlist, a removed song): play the song alone.
            std::string alone = "{\"kind\":\"paths\",\"paths\":[";
            lyric_mobile::jsonQuote(alone, path);
            alone += "],\"start\":";
            lyric_mobile::jsonQuote(alone, path);
            alone += "}";
            code = lyric_play_context(engine, alone.c_str());
        }
        if (code == LYRIC_OK) {
            const std::int64_t positionMs = state->integer("positionMs");
            if (positionMs > 3000) {
                engine->queue->seekWhenAudible(path, static_cast<double>(positionMs) / 1000.0);
            }
        }
        return code;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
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
