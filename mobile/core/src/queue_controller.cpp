#include "queue_controller.hpp"

#include <algorithm>
#include <utility>

namespace lyric_mobile {

namespace {

using lyric::core::ContextDeck;
using lyric::core::QueueFeeder;
using lyric::core::RepeatMode;

// How long a jump (Previous, a second ago) may stay "settling" before it is assumed to have failed. While it
// settles, another Previous is absorbed: the order it would build is based on a song that is not audible yet.
constexpr std::chrono::milliseconds kSettleTimeout{2000};

// The worker's pace. Slow on purpose: the queue holds 16 songs, so topping up is never urgent, and every
// wake-up costs battery with the screen off (TRD 10.2). Commands wake it at once.
constexpr std::chrono::milliseconds kPlayingInterval{500};
constexpr std::chrono::milliseconds kIdleInterval{1500};
// When the queue is nearly empty (the end of a shuffle cycle, the end of a list) the next song must be supplied
// before the engine needs it for a gapless start, so the worker looks again sooner.
constexpr std::chrono::milliseconds kLowQueueInterval{100};
constexpr std::size_t kLowQueueSongs = 3;

// The sleep timer fades the sound out over its last seconds, then pauses.
constexpr double kSleepFadeSeconds = 20.0;
constexpr std::chrono::milliseconds kSleepFadeInterval{150};

}  // namespace

QueueController::QueueController(IPlayback& playback, std::unique_ptr<ContextDeck> deck)
    : playback_(playback), deck_(std::move(deck)) {
    feeder_ = std::make_unique<QueueFeeder>(*deck_);
}

QueueController::~QueueController() {
    stopWorker();
}

bool QueueController::useDeck(std::unique_ptr<ContextDeck> deck) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!deck || !deck->isOpen() || feeder_->hasContext()) {
        return false;
    }
    const RepeatMode mode = feeder_->repeat();
    feeder_.reset();  // it holds a reference to the old deck
    deck_ = std::move(deck);
    feeder_ = std::make_unique<QueueFeeder>(*deck_);
    feeder_->setRepeat(mode);
    return true;
}

// ---------------------------------------------------------------- commands

bool QueueController::playContext(const std::string& key, std::vector<std::string> paths, int startIndex,
                                  std::optional<bool> shuffle, bool rememberShuffle) {
    if (paths.empty()) {
        return false;  // the deck of a shuffled context must never be synced with an empty list (it would be wiped)
    }
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    if (shuffle && rememberShuffle) {
        shuffleSetting_ = *shuffle;
    }
    const bool effectiveShuffle = shuffle.value_or(shuffleSetting_);

    feeder_->setContext(key, std::move(paths), startIndex, effectiveShuffle);
    const std::optional<std::string> first = feeder_->firstTrack();
    if (!first) {
        feeder_->clearContext();
        return false;
    }
    std::vector<std::string> order{*first};
    for (std::string& more : feeder_->take(feeder_->lookahead(kLookahead) - 1, *first)) {
        order.push_back(std::move(more));
    }
    history_.clear();
    if (!issueLocked(order, false)) {
        feeder_->discardPending();  // the songs drawn for this queue were never heard
        return false;
    }
    audibleSeen_ = false;
    requested_ = true;
    poke();
    return true;
}

bool QueueController::next() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    const bool ok = playback_.skipToNext();
    if (ok) {
        poke();
    }
    return ok;
}

bool QueueController::previous() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    if (currentPath_.empty()) {
        return false;
    }
    if (settlingLocked()) {
        return true;  // the last jump has not become audible yet: this tap is absorbed
    }
    if (!playback_.isRunning()) {
        // Playback has finished: play the last song again.
        const bool ok = issueLocked({currentPath_}, false);
        if (ok) {
            poke();
        }
        return ok;
    }
    if (position_ > kRestartAfterSeconds || history_.empty()) {
        return playback_.seek(0.0);
    }
    const std::optional<std::string> back = history_.popLast();
    std::vector<std::string> order{*back, currentPath_};
    const std::vector<std::string> upcoming = playback_.upcomingPaths();
    order.insert(order.end(), upcoming.begin(), upcoming.end());
    if (!issueLocked(order, true)) {
        history_.push(*back);  // nothing changed: the song stays where it was
        return false;
    }
    poke();
    return true;
}

void QueueController::setShuffle(bool on) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    shuffleSetting_ = on;
    if (!feeder_->hasContext() || feeder_->shuffle() == on) {
        return;
    }
    // Songs already mixed in ahead will be heard whatever happens: they count as handled in the deck. Then the
    // waiting queue is thrown away and refilled from the new source. The audible song is not touched.
    const auto upcoming = playback_.upcomingPaths();
    const auto queued = playback_.queuedPaths();
    const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), queued.size());
    for (std::size_t i = 0; i < ahead; ++i) {
        feeder_->dropped(upcoming[i]);
    }
    feeder_->discardPending();
    clearQueueKeepingUserSongsLocked();
    feeder_->setShuffle(on, currentPath_);
    topUpLocked();
    poke();
}

bool QueueController::shuffle() {
    std::lock_guard<std::mutex> lock(mutex_);
    return shuffleSetting_;
}

void QueueController::setRepeat(RepeatMode mode) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    if (mode == feeder_->repeat()) {
        return;
    }
    feeder_->setRepeat(mode);
    rebuildQueueLocked();
    poke();
}

RepeatMode QueueController::repeat() {
    std::lock_guard<std::mutex> lock(mutex_);
    return feeder_->repeat();
}

void QueueController::noteStopped() {
    std::lock_guard<std::mutex> lock(mutex_);
    requested_ = false;
    settling_ = false;
    suppressHistoryPush_ = false;
}

bool QueueController::neverAudible() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    return requested_ && !audibleSeen_ && state_ == PlaybackView::State::Finished;
}

// ---------------------------------------------------------------- observing

QueueInfo QueueController::info() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    QueueInfo out;
    out.hasContext = feeder_->hasContext();
    out.contextKey = feeder_->contextKey();
    out.current = currentPath_;
    out.shuffle = shuffleSetting_;
    out.repeat = feeder_->repeat();
    out.upcoming = playback_.upcomingPaths().size();
    out.history = history_.size();
    out.hasNext = out.upcoming > 0;
    out.hasPrevious = !history_.empty();
    return out;
}

std::string QueueController::currentPath() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    return currentPath_;
}

void QueueController::tick() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    topUpLocked();
}

// Looks at the engine. When a different song has become audible, the bookkeeping for it happens exactly once,
// whoever notices first (the worker or a status call).
bool QueueController::observeLocked() {
    const PlaybackView view = playback_.snapshot();
    state_ = view.state;
    position_ = view.positionSeconds;
    sleepTickLocked(view);
    if (settling_ && (view.state == PlaybackView::State::Finished || view.state == PlaybackView::State::Idle ||
                      now_() - settlingSince_ > kSettleTimeout)) {
        settling_ = false;
        suppressHistoryPush_ = false;
    }
    if (view.trackSerial != 0 && view.trackSerial != serial_) {
        serial_ = view.trackSerial;
        onTrackChangedLocked(view.trackPath);
        return true;
    }
    return false;
}

void QueueController::onTrackChangedLocked(const std::string& newPath) {
    if (!currentPath_.empty() && !suppressHistoryPush_ && newPath != currentPath_) {
        pushHistoryLocked(currentPath_);
    }
    suppressHistoryPush_ = false;
    settling_ = false;
    currentPath_ = newPath;
    audibleSeen_ = true;
    feeder_->trackStarted(newPath);  // a shuffled song now counts as heard
    if (const auto it = userQueued_.find(newPath); it != userQueued_.end()) {
        if (--it->second <= 0) {
            userQueued_.erase(it);
        }
    }
    if (!pendingSeekPath_.empty()) {
        if (newPath == pendingSeekPath_) {
            playback_.seek(pendingSeekSeconds_);
        }
        pendingSeekPath_.clear();  // used, or the song that came first was a different one
    }
    if (onTrackStarted_) {
        try {
            onTrackStarted_(newPath);
        } catch (...) {
        }
    }
}

void QueueController::pushHistoryLocked(const std::string& path) {
    if (path.empty()) {
        return;
    }
    if (!history_.entries().empty() && history_.entries().back() == path) {
        return;  // the same song twice in a row is one entry (a restart or a repeat, not a second visit)
    }
    history_.push(path);
}

// Keeps the engine's queue at kLookahead songs.
void QueueController::topUpLocked() {
    if (!feeder_->hasContext() || !playback_.isRunning()) {
        return;
    }
    const std::size_t want = feeder_->lookahead(kLookahead);
    std::size_t have = playback_.upcomingPaths().size();
    if (have < want) {
        for (const std::string& path : feeder_->take(want - have, currentPath_)) {
            playback_.enqueue(path);
            ++have;
        }
    }
    lowQueue_ = have < std::min(want, kLowQueueSongs);
}

// Throws the waiting queue away and refills it (after repeat changes).
void QueueController::rebuildQueueLocked() {
    if (!feeder_->hasContext()) {
        return;
    }
    const auto upcoming = playback_.upcomingPaths();
    const auto queued = playback_.queuedPaths();
    const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), queued.size());
    for (std::size_t i = 0; i < ahead; ++i) {
        feeder_->dropped(upcoming[i]);
    }
    feeder_->discardPending();
    clearQueueKeepingUserSongsLocked();
    // An in-order walk must resume right after the last song that stays queued ahead (or the audible one),
    // otherwise the songs just thrown away would be skipped.
    feeder_->rewindInOrder(ahead > 0 ? upcoming[ahead - 1] : currentPath_);
    topUpLocked();
}

// Throws the waiting queue away, except the songs the user queued by hand: they go straight back in, in order.
void QueueController::clearQueueKeepingUserSongsLocked() {
    std::vector<std::string> keep;
    if (!userQueued_.empty()) {
        std::map<std::string, int> left = userQueued_;
        for (const std::string& path : playback_.queuedPaths()) {
            const auto it = left.find(path);
            if (it == left.end() || it->second <= 0) {
                break;  // user songs sit at the front of the waiting queue
            }
            --it->second;
            keep.push_back(path);
        }
    }
    playback_.clearQueue();
    for (std::size_t i = 0; i < keep.size(); ++i) {
        playback_.insertQueued(i, keep[i]);
    }
}

// How many songs at the front of the waiting queue were put there by the user.
std::size_t QueueController::userSongsWaitingLocked() {
    std::size_t n = 0;
    std::map<std::string, int> left = userQueued_;
    for (const std::string& path : playback_.queuedPaths()) {
        const auto it = left.find(path);
        if (it == left.end() || it->second <= 0) {
            break;
        }
        --it->second;
        ++n;
    }
    return n;
}

void QueueController::playNext(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    playback_.insertQueued(0, path);
    ++userQueued_[path];
    poke();
}

void QueueController::addToQueue(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    playback_.insertQueued(userSongsWaitingLocked(), path);
    ++userQueued_[path];
    poke();
}

bool QueueController::removeUpcoming(std::size_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    const auto upcoming = playback_.upcomingPaths();
    const auto queued = playback_.queuedPaths();
    const std::size_t mixedAhead = upcoming.size() - std::min(upcoming.size(), queued.size());
    if (index < mixedAhead || index >= upcoming.size()) {
        return false;  // already mixed in ahead of the speakers: it cannot be taken back
    }
    const std::string path = upcoming[index];
    if (!playback_.removeQueued(index - mixedAhead)) {
        return false;
    }
    if (const auto it = userQueued_.find(path); it != userQueued_.end()) {
        if (--it->second <= 0) {
            userQueued_.erase(it);
        }
    } else {
        feeder_->dropped(path);  // a shuffled song taken out of the queue counts as handled, not as pending forever
    }
    topUpLocked();
    poke();
    return true;
}

bool QueueController::jumpToUpcoming(std::size_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    const auto upcoming = playback_.upcomingPaths();
    if (index >= upcoming.size() || settlingLocked()) {
        return false;
    }
    std::vector<std::string> order(upcoming.begin() + static_cast<std::ptrdiff_t>(index), upcoming.end());
    if (!issueLocked(order, false)) {
        return false;
    }
    // The songs jumped over are not in the engine any more: a shuffled one must not stay "pending" in the deck.
    for (std::size_t i = 0; i < index; ++i) {
        if (const auto it = userQueued_.find(upcoming[i]); it != userQueued_.end()) {
            if (--it->second <= 0) {
                userQueued_.erase(it);
            }
        } else {
            feeder_->dropped(upcoming[i]);
        }
    }
    poke();
    return true;
}

std::vector<std::string> QueueController::upcoming() {
    std::lock_guard<std::mutex> lock(mutex_);
    observeLocked();
    return playback_.upcomingPaths();
}

void QueueController::seekWhenAudible(const std::string& path, double seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    pendingSeekPath_ = path;
    pendingSeekSeconds_ = seconds;
}

void QueueController::setOnTrackStarted(std::function<void(const std::string&)> callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    onTrackStarted_ = std::move(callback);
}

// ---------------------------------------------------------------- sleep timer

double QueueController::sleepRemainingLocked(const PlaybackView& view) const {
    if (sleepEndOfSong_) {
        return std::max(0.0, view.durationSeconds - view.positionSeconds);
    }
    return std::chrono::duration<double>(sleepDeadline_ - now_()).count();
}

void QueueController::endSleepLocked(bool restoreVolume) {
    if (sleepFading_ && restoreVolume) {
        playback_.setVolume(sleepSavedVolume_);
    }
    sleepActive_ = false;
    sleepEndOfSong_ = false;
    sleepFading_ = false;
    sleepNearEnd_ = false;
}

// One look at the timer (called with every look at the engine): fade in the last seconds, pause at the end.
void QueueController::sleepTickLocked(const PlaybackView& view) {
    if (!sleepActive_) {
        return;
    }
    const bool songEnded = sleepEndOfSong_ && view.state == PlaybackView::State::Finished;
    const double remaining = sleepRemainingLocked(view);
    if (songEnded || remaining <= 0.15) {
        if (view.state == PlaybackView::State::Playing || view.state == PlaybackView::State::Paused) {
            playback_.pause();
        }
        endSleepLocked(true);  // the volume is back at its level for the next time the user presses play
        return;
    }
    const double fade = kSleepFadeSeconds;
    if (remaining < fade) {
        if (!sleepFading_) {
            sleepFading_ = true;
            sleepSavedVolume_ = playback_.volume();
        }
        const double f = remaining / fade;
        playback_.setVolume(sleepSavedVolume_ * static_cast<float>(f * f));  // squared: the fade sounds even
        sleepNearEnd_ = true;
    } else if (sleepFading_) {
        playback_.setVolume(sleepSavedVolume_);  // the timer was extended: back to full
        sleepFading_ = false;
        sleepNearEnd_ = false;
    }
}

void QueueController::setSleepTimer(std::chrono::seconds duration) {
    std::lock_guard<std::mutex> lock(mutex_);
    endSleepLocked(true);
    if (duration.count() <= 0) {
        return;
    }
    sleepActive_ = true;
    sleepEndOfSong_ = false;
    sleepDeadline_ = now_() + duration;
    poke();
}

void QueueController::sleepAtEndOfSong() {
    std::lock_guard<std::mutex> lock(mutex_);
    endSleepLocked(true);
    sleepActive_ = true;
    sleepEndOfSong_ = true;
    poke();
}

void QueueController::cancelSleep() {
    std::lock_guard<std::mutex> lock(mutex_);
    endSleepLocked(true);
}

void QueueController::extendSleep(std::chrono::seconds extra) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!sleepActive_ || extra.count() <= 0) {
        return;
    }
    const PlaybackView view = playback_.snapshot();
    if (sleepEndOfSong_) {
        sleepEndOfSong_ = false;
        sleepDeadline_ = now_() + std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::duration<double>(std::max(0.0, view.durationSeconds - view.positionSeconds))) + extra;
    } else {
        sleepDeadline_ += extra;
    }
    sleepTickLocked(view);  // leaves the fade at once if the new time is far enough away
}

SleepState QueueController::sleepState() {
    std::lock_guard<std::mutex> lock(mutex_);
    SleepState out;
    if (!sleepActive_) {
        return out;
    }
    out.active = true;
    out.endOfSong = sleepEndOfSong_;
    out.remainingSeconds = std::max(0.0, sleepRemainingLocked(playback_.snapshot()));
    return out;
}

void QueueController::setClockForTests(std::function<std::chrono::steady_clock::time_point()> now) {
    std::lock_guard<std::mutex> lock(mutex_);
    now_ = std::move(now);
}

// Starts `order` in the engine. The song we leave is behind us unless `suppressHistoryPush` says it is ahead.
bool QueueController::issueLocked(const std::vector<std::string>& order, bool suppressHistoryPush) {
    suppressHistoryPush_ = suppressHistoryPush;
    if (!playback_.playOrder(order)) {
        suppressHistoryPush_ = false;
        return false;
    }
    settling_ = true;
    settlingSince_ = now_();
    return true;
}

bool QueueController::settlingLocked() const {
    return settling_ && now_() - settlingSince_ <= kSettleTimeout;
}

// ---------------------------------------------------------------- worker thread

void QueueController::poke() {
    poke_ = true;
    wake_.notify_one();
}

void QueueController::startWorker() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (worker_.joinable()) {
        return;
    }
    stopWorker_ = false;
    worker_ = std::thread([this] { workerLoop(); });
}

void QueueController::stopWorker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopWorker_ = true;
        wake_.notify_all();
    }
    if (worker_.joinable()) {
        worker_.join();
    }
}

void QueueController::workerLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stopWorker_) {
        try {
            observeLocked();
            topUpLocked();
        } catch (...) {
            // A failed pass (for example a database error) must not end the thread: the next pass tries again.
        }
        auto interval = state_ != PlaybackView::State::Playing ? kIdleInterval
                        : lowQueue_                              ? kLowQueueInterval
                                                                 : kPlayingInterval;
        if (sleepNearEnd_) {
            interval = std::min(interval, kSleepFadeInterval);
        }
        wake_.wait_for(lock, interval, [this] { return stopWorker_ || poke_; });
        poke_ = false;
    }
}

}  // namespace lyric_mobile
