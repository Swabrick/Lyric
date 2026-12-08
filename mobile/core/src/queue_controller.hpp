#pragma once

// The mobile queue controller: decides WHAT plays next, keeps the engine supplied, and remembers what was heard.
//
// It is the Qt-free counterpart of the queue half of the desktop PlayerController (src/ui/PlayerController.cpp):
// the same QueueFeeder, ContextDeck (persistent shuffle) and PlayHistory from the shared core, and the same rules
// (keep 16 songs queued, Previous walks the history, switching shuffle keeps the audible song). What is new is
// that it runs its own small worker thread, so the queue keeps being topped up while the UI is closed (the
// playback service outlives the activity), and that it talks to the engine through the tiny IPlayback interface,
// so every rule can be tested without audio.

#include "Lyric/core/ContextDeck.hpp"
#include "Lyric/core/PlayHistory.hpp"
#include "Lyric/core/QueueFeeder.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace lyric_mobile {

/// What the controller reads from the engine (a copy of the fields of AudioEngine's TransportSnapshot it needs).
struct PlaybackView {
    enum class State { Idle, Playing, Paused, Finished };
    State state = State::Idle;
    std::string trackPath;            ///< the audible song; empty before the first one is heard
    std::uint64_t trackSerial = 0;    ///< changes whenever a DIFFERENT song becomes audible; 0 = none yet
    double positionSeconds = 0.0;
    double durationSeconds = 0.0;
};

/// The part of the audio engine the controller needs. AudioEngine implements it through a small adapter
/// (lyric_c.cpp); the tests implement it with a fake.
class IPlayback {
public:
    virtual ~IPlayback() = default;
    virtual PlaybackView snapshot() const = 0;
    /// Everything that will play after the audible song: songs already mixed in ahead, then the queue.
    virtual std::vector<std::string> upcomingPaths() const = 0;
    /// Only the part of upcomingPaths() the engine has not mixed in yet (what clearQueue() would remove).
    virtual std::vector<std::string> queuedPaths() const = 0;
    virtual void enqueue(const std::string& path) = 0;
    virtual void clearQueue() = 0;
    /// Replaces everything that would play with `order` and starts order[0] now.
    virtual bool playOrder(const std::vector<std::string>& order) = 0;
    virtual bool skipToNext() = 0;
    virtual bool isRunning() const = 0;
    virtual bool seek(double seconds) = 0;
    /// Inserts into the waiting queue (index 0 = first song not yet mixed in; clamped to the end).
    virtual void insertQueued(std::size_t index, const std::string& path) = 0;
    /// Removes a waiting song (index into queuedPaths()).
    virtual bool removeQueued(std::size_t index) = 0;
    virtual void pause() = 0;
    /// The output gain (1.0 = full). Only the sleep timer's fade-out uses it.
    virtual void setVolume(float linearGain) = 0;
    virtual float volume() const = 0;
};

/// The sleep timer as the UI shows it.
struct SleepState {
    bool active = false;
    bool endOfSong = false;       ///< stops when the audible song ends instead of after a time
    double remainingSeconds = 0;  ///< until playback stops (to the end of the song when endOfSong)
};

/// A summary of the queue for the shells and the UI.
struct QueueInfo {
    bool hasContext = false;
    std::string contextKey;
    std::string current;              ///< the audible song, "" if none yet
    bool shuffle = false;             ///< the shuffle setting (what the button shows)
    lyric::core::RepeatMode repeat = lyric::core::RepeatMode::Off;
    bool hasNext = false;             ///< something is waiting after the audible song
    bool hasPrevious = false;         ///< a song was played before this one
    std::size_t upcoming = 0;
    std::size_t history = 0;
};

class QueueController {
public:
    /// How many songs are kept queued ahead of the audible one (the desktop's kLookahead).
    static constexpr std::size_t kLookahead = 16;
    /// "Previous" restarts the song when it has played longer than this.
    static constexpr double kRestartAfterSeconds = 3.0;

    /// `deck` holds the persistent shuffle state (":memory:" until lyric_queue_open gives it a file).
    QueueController(IPlayback& playback, std::unique_ptr<lyric::core::ContextDeck> deck);
    ~QueueController();
    QueueController(const QueueController&) = delete;
    QueueController& operator=(const QueueController&) = delete;

    /// Swaps in a different deck (a file one). Refused (false) while a context is running or if `deck` is not open.
    bool useDeck(std::unique_ptr<lyric::core::ContextDeck> deck);

    /// Starts playing a context (the library, an album, a single file) from `paths`, from row `startIndex`
    /// (-1: the controller chooses, which in a shuffled context means a random draw). `shuffle` forces
    /// shuffle on or off for THIS context; when it is empty the shuffle setting decides. `rememberShuffle`
    /// also stores a forced value as the new setting. Returns false if `paths` is empty or the engine
    /// refused to start. Never touches the deck with an empty list.
    bool playContext(const std::string& key, std::vector<std::string> paths, int startIndex,
                     std::optional<bool> shuffle = std::nullopt, bool rememberShuffle = false);

    /// Next: ends the audible song and starts the next one.
    bool next();
    /// Previous: restarts the song after 3 s, or when there is nothing behind it; otherwise plays the song that
    /// played before. (A second tap while the first is still settling, up to 2 s, is absorbed.)
    bool previous();

    /// Switches shuffle on or off. The audible song keeps playing and is never skipped; the waiting queue is rebuilt.
    void setShuffle(bool on);
    bool shuffle();
    void setRepeat(lyric::core::RepeatMode mode);
    lyric::core::RepeatMode repeat();

    /// The engine was stopped by the user: nothing is being requested any more.
    void noteStopped();

    /// True when a song was requested and the engine has finished without any song ever becoming audible
    /// (a file that opened but would not decode). Notices a change first, so it is accurate without the worker.
    bool neverAudible();

    /// One pass of the worker: notice a new audible song, then top the queue up. Public for the tests.
    void tick();

    /// A summary of the queue; notices a new audible song first, so the answer is current.
    QueueInfo info();

    /// The path of the audible song as the controller last saw it.
    std::string currentPath();

    // ---- the waiting queue, edited by the user ----
    /// Makes `path` the next song to play (after songs the engine has already mixed in).
    void playNext(const std::string& path);
    /// Adds `path` after the songs the user already queued, but before the context's own songs.
    void addToQueue(const std::string& path);
    /// Removes the song at `index` of upcoming(). False if that song is already mixed in or the index is bad.
    bool removeUpcoming(std::size_t index);
    /// Skips ahead: plays upcoming()[index] now; the songs before it are skipped, not lost from the shuffle.
    bool jumpToUpcoming(std::size_t index);
    /// Everything that will play after the audible song.
    std::vector<std::string> upcoming();

    /// After a restore: once `path` becomes audible, jump to `seconds` in it (once). A different first song cancels it.
    void seekWhenAudible(const std::string& path, double seconds);

    // ---- sleep timer ----
    /// Stops playback after `duration` (fading out over the last 20 s). A zero or negative duration cancels it.
    void setSleepTimer(std::chrono::seconds duration);
    /// Stops playback when the audible song ends (fading out over its last seconds).
    void sleepAtEndOfSong();
    void cancelSleep();
    /// Adds time to a running timer (an end-of-song timer becomes a timer of the rest of the song plus `extra`).
    void extendSleep(std::chrono::seconds extra);
    SleepState sleepState();
    /// For tests: replaces the clock the timer uses.
    void setClockForTests(std::function<std::chrono::steady_clock::time_point()> now);

    /// Called (with the controller locked) each time a different song becomes audible: the library records a play.
    void setOnTrackStarted(std::function<void(const std::string&)> callback);

    /// The worker thread: ticks about every half second while playing, and at once after a command.
    void startWorker();
    void stopWorker();

private:
    bool observeLocked();
    void onTrackChangedLocked(const std::string& newPath);
    void topUpLocked();
    void rebuildQueueLocked();
    void clearQueueKeepingUserSongsLocked();
    void sleepTickLocked(const PlaybackView& view);
    void endSleepLocked(bool restoreVolume);
    double sleepRemainingLocked(const PlaybackView& view) const;
    std::size_t userSongsWaitingLocked();
    void pushHistoryLocked(const std::string& path);
    bool issueLocked(const std::vector<std::string>& order, bool suppressHistoryPush);
    bool settlingLocked() const;
    void poke();
    void workerLoop();

    IPlayback& playback_;
    std::mutex mutex_;
    std::unique_ptr<lyric::core::ContextDeck> deck_;  // declared before feeder_: the feeder holds a reference to it
    std::unique_ptr<lyric::core::QueueFeeder> feeder_;
    lyric::core::PlayHistory history_;

    std::string currentPath_;
    std::uint64_t serial_ = 0;
    double position_ = 0.0;
    PlaybackView::State state_ = PlaybackView::State::Idle;

    bool shuffleSetting_ = false;
    bool suppressHistoryPush_ = false;  ///< the song we are leaving is AHEAD of us (after Previous), not behind

    bool requested_ = false;            ///< a song has been requested and not stopped since
    bool audibleSeen_ = false;          ///< some song has become audible since the request

    std::map<std::string, int> userQueued_;  ///< songs the user queued that have not been heard yet (path -> count)
    std::function<void(const std::string&)> onTrackStarted_;

    std::string pendingSeekPath_;
    double pendingSeekSeconds_ = 0;

    // sleep timer
    bool sleepActive_ = false;
    bool sleepEndOfSong_ = false;
    bool sleepFading_ = false;
    bool sleepNearEnd_ = false;         ///< inside the fade: the worker looks again soon
    float sleepSavedVolume_ = 1.0f;
    std::chrono::steady_clock::time_point sleepDeadline_;
    std::function<std::chrono::steady_clock::time_point()> now_ = [] { return std::chrono::steady_clock::now(); };

    bool settling_ = false;             ///< a jump was issued and its first song is not audible yet
    std::chrono::steady_clock::time_point settlingSince_;

    std::condition_variable wake_;
    bool poke_ = false;
    bool lowQueue_ = false;             ///< the engine's queue was nearly empty at the last pass: the worker looks again soon
    bool stopWorker_ = false;
    std::thread worker_;
};

}  // namespace lyric_mobile
