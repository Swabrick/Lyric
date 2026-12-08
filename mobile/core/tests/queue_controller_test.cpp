// Tests of the mobile queue controller against a fake engine. The shuffle deck, feeder and history are the
// real shared-core classes with real SQLite, so these tests prove the rules the app relies on:
//   - a shuffled context plays every song once before any repeat, also across a restart of the app;
//   - Next, Previous, repeat and shuffle on/off never skip or lose a song;
//   - the queue is kept filled and nothing is left "pending" forever.

#include "queue_controller.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using lyric::core::ContextDeck;
using lyric::core::RepeatMode;
using lyric_mobile::IPlayback;
using lyric_mobile::PlaybackView;
using lyric_mobile::QueueController;

namespace {

// A stand-in for the audio engine with the same queue semantics as AudioEngine:
//  playOrder replaces everything and starts order[0]; skipToNext moves on; the last song heard ends playback.
class FakePlayback final : public IPlayback {
public:
    PlaybackView snapshot() const override {
        std::lock_guard<std::mutex> l(m_);
        PlaybackView v;
        v.state = state_;
        v.trackPath = serial_ != 0 ? current_ : "";
        v.trackSerial = serial_;
        v.positionSeconds = position_;
        v.durationSeconds = duration_;
        return v;
    }
    void pause() override {
        std::lock_guard<std::mutex> l(m_);
        if (running_) state_ = PlaybackView::State::Paused;
        ++pauses_;
    }
    void setVolume(float v) override {
        std::lock_guard<std::mutex> l(m_);
        volume_ = v;
    }
    float volume() const override {
        std::lock_guard<std::mutex> l(m_);
        return volume_;
    }
    std::vector<std::string> upcomingPaths() const override {
        std::lock_guard<std::mutex> l(m_);
        return {queue_.begin(), queue_.end()};
    }
    std::vector<std::string> queuedPaths() const override {
        std::lock_guard<std::mutex> l(m_);
        if (queue_.size() <= mixedAhead_) return {};
        return {queue_.begin() + static_cast<std::ptrdiff_t>(mixedAhead_), queue_.end()};
    }
    void enqueue(const std::string& path) override {
        std::lock_guard<std::mutex> l(m_);
        queue_.push_back(path);
        ++enqueued_;
    }
    void clearQueue() override {
        std::lock_guard<std::mutex> l(m_);
        // Songs mixed in ahead cannot be removed (as in the real engine).
        while (queue_.size() > mixedAhead_) queue_.pop_back();
    }
    bool playOrder(const std::vector<std::string>& order) override {
        std::lock_guard<std::mutex> l(m_);
        ++playOrderCalls_;
        if (refusePlayOrder_) return false;
        if (order.empty()) {
            stopLocked();
            return true;
        }
        if (deferred_) {
            pending_ = order;
            return true;
        }
        applyOrderLocked(order);
        return true;
    }
    bool skipToNext() override {
        std::lock_guard<std::mutex> l(m_);
        if (!running_) return false;
        advanceLocked();
        return true;
    }
    bool isRunning() const override {
        std::lock_guard<std::mutex> l(m_);
        return running_;
    }
    bool seek(double seconds) override {
        std::lock_guard<std::mutex> l(m_);
        if (!running_) return false;
        position_ = seconds;
        ++seeks_;
        return true;
    }

    void insertQueued(std::size_t index, const std::string& path) override {
        std::lock_guard<std::mutex> l(m_);
        const std::size_t at = std::min(mixedAhead_ + index, queue_.size());
        queue_.insert(queue_.begin() + static_cast<std::ptrdiff_t>(at), path);
    }
    bool removeQueued(std::size_t index) override {
        std::lock_guard<std::mutex> l(m_);
        const std::size_t at = mixedAhead_ + index;
        if (at >= queue_.size()) return false;
        queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(at));
        return true;
    }

    // ---- test controls ----
    void finishSong() {  // the audible song ends by itself
        std::lock_guard<std::mutex> l(m_);
        if (running_) advanceLocked();
    }
    void setPosition(double s) { std::lock_guard<std::mutex> l(m_); position_ = s; }
    void setDuration(double s) { std::lock_guard<std::mutex> l(m_); duration_ = s; }
    int pauses() const { std::lock_guard<std::mutex> l(m_); return pauses_; }
    bool paused() const { std::lock_guard<std::mutex> l(m_); return state_ == PlaybackView::State::Paused; }
    void stop() { std::lock_guard<std::mutex> l(m_); stopLocked(); }
    void setDeferred(bool d) { std::lock_guard<std::mutex> l(m_); deferred_ = d; }
    void makeAudible() {  // a deferred playOrder becomes audible
        std::lock_guard<std::mutex> l(m_);
        if (pending_) {
            applyOrderLocked(*pending_);
            pending_.reset();
        }
    }
    void setMixedAhead(std::size_t n) { std::lock_guard<std::mutex> l(m_); mixedAhead_ = n; }
    void setRefusePlayOrder(bool r) { std::lock_guard<std::mutex> l(m_); refusePlayOrder_ = r; }
    void markUnplayable(const std::string& p) { std::lock_guard<std::mutex> l(m_); unplayable_.insert(p); }
    std::string current() const { std::lock_guard<std::mutex> l(m_); return serial_ != 0 ? current_ : ""; }
    bool finished() const { std::lock_guard<std::mutex> l(m_); return state_ == PlaybackView::State::Finished; }
    int seeks() const { std::lock_guard<std::mutex> l(m_); return seeks_; }
    int playOrderCalls() const { std::lock_guard<std::mutex> l(m_); return playOrderCalls_; }
    int enqueued() const { std::lock_guard<std::mutex> l(m_); return enqueued_; }

private:
    void stopLocked() {
        running_ = false;
        state_ = PlaybackView::State::Idle;
        queue_.clear();
        serial_ = 0;
        current_.clear();
        position_ = 0;
    }
    // Starts the first playable song of `order`; the rest become the queue.
    void applyOrderLocked(const std::vector<std::string>& order) {
        queue_.assign(order.begin(), order.end());
        running_ = true;
        state_ = PlaybackView::State::Playing;
        startFrontLocked();
    }
    // Makes the front of the queue audible, skipping songs that cannot be played (as the engine does).
    void startFrontLocked() {
        while (!queue_.empty() && unplayable_.count(queue_.front()) != 0) queue_.pop_front();
        if (queue_.empty()) {
            running_ = false;
            state_ = PlaybackView::State::Finished;
            return;
        }
        current_ = queue_.front();
        queue_.pop_front();
        serial_ = ++counter_;
        position_ = 0;
    }
    void advanceLocked() {
        if (queue_.empty()) {
            running_ = false;
            state_ = PlaybackView::State::Finished;  // the last song was heard to its end; it stays audible
            return;
        }
        startFrontLocked();
    }

    mutable std::mutex m_;
    PlaybackView::State state_ = PlaybackView::State::Idle;
    std::string current_;
    std::uint64_t serial_ = 0;
    std::uint64_t counter_ = 0;
    double position_ = 0;
    double duration_ = 200.0;
    float volume_ = 1.0f;
    int pauses_ = 0;
    std::deque<std::string> queue_;
    std::size_t mixedAhead_ = 0;
    bool running_ = false;
    bool deferred_ = false;
    bool refusePlayOrder_ = false;
    std::optional<std::vector<std::string>> pending_;
    std::set<std::string> unplayable_;
    int seeks_ = 0;
    int playOrderCalls_ = 0;
    int enqueued_ = 0;
};

std::vector<std::string> makeLibrary(int n) {
    std::vector<std::string> out;
    for (int i = 0; i < n; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "/music/s%03d.mp3", i);
        out.emplace_back(buf);
    }
    return out;
}

struct Rig {
    explicit Rig(const std::string& deckPath = ":memory:")
        : controller(fake, std::make_unique<ContextDeck>(deckPath, /*seed*/ 12345)) {}
    FakePlayback fake;
    QueueController controller;

    // Plays on until the engine finishes or `maxSongs` songs were heard; returns the songs heard, in order.
    std::vector<std::string> playThrough(std::size_t maxSongs) {
        std::vector<std::string> heard;
        controller.tick();
        if (fake.current().empty()) return heard;
        heard.push_back(fake.current());
        while (heard.size() < maxSongs) {
            fake.finishSong();
            controller.tick();
            if (fake.finished()) break;
            heard.push_back(fake.current());
        }
        return heard;
    }
};

std::filesystem::path tempDeck(const char* name) {
    auto p = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    for (const char* ext : {"", "-wal", "-shm"}) {
        std::filesystem::remove(p.string() + ext, ec);
    }
    return p;
}

bool allDistinct(const std::vector<std::string>& v) {
    return std::set<std::string>(v.begin(), v.end()).size() == v.size();
}

}  // namespace

// ------------------------------------------------------------------ ordered contexts

TEST(QueueControllerTest, OrderedContextStartsAtTheChosenSongAndKeepsSixteenQueued) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, 5, false));
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[5]);
    const auto up = r.fake.upcomingPaths();
    ASSERT_EQ(up.size(), QueueController::kLookahead);
    for (std::size_t i = 0; i < up.size(); ++i) EXPECT_EQ(up[i], lib[6 + i]);
}

TEST(QueueControllerTest, OrderedContextPlaysTheRestInOrderThenFinishes) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, 5, false));
    const auto heard = r.playThrough(1000);
    ASSERT_EQ(heard.size(), 35u);
    for (std::size_t i = 0; i < heard.size(); ++i) EXPECT_EQ(heard[i], lib[5 + i]);
    EXPECT_TRUE(r.fake.finished());
    const auto info = r.controller.info();
    EXPECT_FALSE(info.hasNext);
    EXPECT_TRUE(info.hasPrevious);
}

TEST(QueueControllerTest, EmptyContextIsRefusedAndStartsNothing) {
    Rig r;
    EXPECT_FALSE(r.controller.playContext("library", {}, 0, false));
    EXPECT_EQ(r.fake.playOrderCalls(), 0);
}

TEST(QueueControllerTest, SingleFileDoesNotChangeTheShuffleSetting) {
    Rig r;
    r.controller.setShuffle(true);
    ASSERT_TRUE(r.controller.playContext("file:/music/one.mp3", {"/music/one.mp3"}, 0, false));
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), "/music/one.mp3");
    EXPECT_TRUE(r.controller.shuffle());      // the setting is untouched
    EXPECT_FALSE(r.controller.info().hasNext);  // a queue of one
}

// ------------------------------------------------------------------ Next and Previous

TEST(QueueControllerTest, NextMovesOnAndPreviousWalksBack) {
    Rig r;
    const auto lib = makeLibrary(30);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    ASSERT_TRUE(r.controller.next());
    r.controller.tick();
    ASSERT_TRUE(r.controller.next());
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[2]);

    ASSERT_TRUE(r.controller.previous());  // within 3 s: goes back
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[1]);
    auto up = r.fake.upcomingPaths();
    ASSERT_GE(up.size(), 2u);
    EXPECT_EQ(up[0], lib[2]);  // the song we left is next in line again
    EXPECT_EQ(up[1], lib[3]);

    r.controller.tick();
    ASSERT_TRUE(r.controller.next());  // forward again: lib[2], not lib[2] twice
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[2]);
    // history is [lib0, lib1]; the song left by Previous was not pushed behind us
    const auto info = r.controller.info();
    EXPECT_EQ(info.history, 2u);
}

TEST(QueueControllerTest, PreviousAfterThreeSecondsRestartsTheSong) {
    Rig r;
    const auto lib = makeLibrary(10);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    ASSERT_TRUE(r.controller.next());
    r.controller.tick();
    r.fake.setPosition(3.5);
    ASSERT_TRUE(r.controller.previous());
    EXPECT_EQ(r.fake.seeks(), 1);
    EXPECT_EQ(r.fake.current(), lib[1]);  // still the same song
}

TEST(QueueControllerTest, PreviousOnTheFirstSongRestartsIt) {
    Rig r;
    const auto lib = makeLibrary(10);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    ASSERT_TRUE(r.controller.previous());
    EXPECT_EQ(r.fake.seeks(), 1);
    EXPECT_EQ(r.fake.current(), lib[0]);
    EXPECT_FALSE(r.controller.info().hasPrevious);
}

TEST(QueueControllerTest, PreviousAfterTheQueueEndedPlaysTheLastSongAgain) {
    Rig r;
    const auto lib = makeLibrary(3);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.playThrough(100);
    ASSERT_TRUE(r.fake.finished());
    ASSERT_TRUE(r.controller.previous());
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[2]);
    EXPECT_FALSE(r.fake.finished());
}

TEST(QueueControllerTest, ASecondPreviousWhileTheFirstSettlesIsAbsorbed) {
    Rig r;
    const auto lib = makeLibrary(20);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(r.controller.next());
        r.controller.tick();
    }
    ASSERT_EQ(r.fake.current(), lib[3]);

    r.fake.setDeferred(true);
    ASSERT_TRUE(r.controller.previous());
    const int calls = r.fake.playOrderCalls();
    ASSERT_TRUE(r.controller.previous());  // absorbed: the first jump is not audible yet
    EXPECT_EQ(r.fake.playOrderCalls(), calls);

    r.fake.makeAudible();
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[2]);
    // now settled: another Previous works and nothing was lost
    r.fake.setDeferred(false);
    ASSERT_TRUE(r.controller.previous());
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[1]);
    const auto up = r.fake.upcomingPaths();
    ASSERT_GE(up.size(), 2u);
    EXPECT_EQ(up[0], lib[2]);
    EXPECT_EQ(up[1], lib[3]);
}

TEST(QueueControllerTest, RefusedPreviousLeavesHistoryAndStateAlone) {
    Rig r;
    const auto lib = makeLibrary(10);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    ASSERT_TRUE(r.controller.next());
    r.controller.tick();
    r.fake.setRefusePlayOrder(true);
    EXPECT_FALSE(r.controller.previous());
    EXPECT_EQ(r.controller.info().history, 1u);
    r.fake.setRefusePlayOrder(false);
    ASSERT_TRUE(r.controller.previous());
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[0]);
}

// ------------------------------------------------------------------ shuffle

TEST(QueueControllerTest, ShufflePlaysEverySongOnceBeforeAnyRepeat) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    const auto heard = r.playThrough(1000);
    EXPECT_EQ(heard.size(), 40u);
    EXPECT_TRUE(allDistinct(heard));
    EXPECT_EQ(std::set<std::string>(heard.begin(), heard.end()), std::set<std::string>(lib.begin(), lib.end()));
}

TEST(QueueControllerTest, ShuffleWithRepeatAllGivesCleanCycles) {
    Rig r;
    const auto lib = makeLibrary(40);
    r.controller.setRepeat(RepeatMode::All);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    const auto heard = r.playThrough(120);
    ASSERT_EQ(heard.size(), 120u);
    for (int cycle = 0; cycle < 3; ++cycle) {
        const std::vector<std::string> part(heard.begin() + cycle * 40, heard.begin() + (cycle + 1) * 40);
        EXPECT_TRUE(allDistinct(part)) << "cycle " << cycle;
        EXPECT_EQ(part.size(), 40u);
    }
    EXPECT_NE(heard[39], heard[40]);  // the last song of a cycle does not open the next
    EXPECT_NE(heard[79], heard[80]);
}

TEST(QueueControllerTest, ShuffleStartsAtTheChosenSongThenDraws) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, 7, true));
    const auto heard = r.playThrough(1000);
    ASSERT_EQ(heard.size(), 40u);
    EXPECT_EQ(heard[0], lib[7]);
    EXPECT_TRUE(allDistinct(heard));
}

TEST(QueueControllerTest, ShuffleContinuesWithoutRepeatsAfterTheAppIsKilled) {
    const auto deckFile = tempDeck("lyric_qc_restart.db");
    const auto lib = makeLibrary(40);
    std::vector<std::string> before;
    {
        Rig a(deckFile.string());
        ASSERT_TRUE(a.controller.playContext("library", lib, -1, true));
        before = a.playThrough(10);  // ten songs heard; fifteen more were already queued, never heard
        ASSERT_EQ(before.size(), 10u);
    }  // the app dies here
    {
        Rig b(deckFile.string());
        ASSERT_TRUE(b.controller.playContext("library", lib, -1, true));
        const auto after = b.playThrough(1000);
        EXPECT_EQ(after.size(), 30u);  // exactly the songs not yet heard
        EXPECT_TRUE(allDistinct(after));
        for (const auto& s : before) EXPECT_EQ(std::count(after.begin(), after.end(), s), 0) << s;
    }
    std::error_code ec;
    std::filesystem::remove(deckFile, ec);
}

TEST(QueueControllerTest, TheDeckIsKeptPerContext) {
    Rig r;
    const auto lib = makeLibrary(20);
    const std::vector<std::string> album(lib.begin(), lib.begin() + 5);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    r.playThrough(8);
    ASSERT_TRUE(r.controller.playContext("album:1", album, -1, true));
    const auto heard = r.playThrough(1000);
    EXPECT_EQ(heard.size(), 5u);  // the album's own deck, untouched by the library's progress
    EXPECT_TRUE(allDistinct(heard));
}

TEST(QueueControllerTest, SwitchingShuffleOnKeepsTheAudibleSongAndLosesNothing) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, 10, false));
    r.controller.tick();
    for (int i = 0; i < 3; ++i) {
        r.fake.finishSong();
        r.controller.tick();
    }
    const std::string playing = r.fake.current();
    ASSERT_EQ(playing, lib[13]);

    r.controller.setShuffle(true);
    EXPECT_EQ(r.fake.current(), playing);  // not skipped, not restarted
    EXPECT_EQ(r.fake.upcomingPaths().size(), QueueController::kLookahead);
    EXPECT_TRUE(r.controller.info().shuffle);

    auto heard = r.playThrough(1000);
    EXPECT_EQ(heard.front(), playing);
    EXPECT_TRUE(allDistinct(heard));
    // The shuffled remainder does not play the song that is audible again.
    EXPECT_EQ(std::count(heard.begin(), heard.end(), playing), 1);
}

TEST(QueueControllerTest, SwitchingShuffleOffContinuesInOrderAfterTheAudibleSong) {
    Rig r;
    const auto lib = makeLibrary(40);
    ASSERT_TRUE(r.controller.playContext("library", lib, 7, true));
    r.controller.tick();
    const std::string playing = r.fake.current();
    r.controller.setShuffle(false);
    EXPECT_EQ(r.fake.current(), playing);
    const auto up = r.fake.upcomingPaths();
    ASSERT_FALSE(up.empty());
    const auto it = std::find(lib.begin(), lib.end(), playing);
    ASSERT_NE(it, lib.end());
    const std::size_t idx = static_cast<std::size_t>(it - lib.begin());
    for (std::size_t i = 0; i < up.size() && idx + 1 + i < lib.size(); ++i) EXPECT_EQ(up[i], lib[idx + 1 + i]);
}

TEST(QueueControllerTest, SongsAlreadyMixedInAheadAreNotDrawnAgainWhenShuffleTurnsOff) {
    Rig r;
    const auto lib = makeLibrary(30);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    r.controller.tick();
    r.fake.setMixedAhead(1);  // the engine has already mixed the next song in
    const std::string ahead = r.fake.upcomingPaths().front();
    r.controller.setShuffle(false);
    r.controller.setShuffle(true);  // and back on: the song that was mixed ahead counts as handled
    const auto heard = r.playThrough(1000);
    EXPECT_EQ(std::count(heard.begin(), heard.end(), ahead), 1);
}

TEST(QueueControllerTest, NothingIsLeftPendingAfterAMixOfNextAndPrevious) {
    // After any mix of commands, running a shuffled context to its end must hear every song:
    // a song that was drawn but dropped on the floor would stay "pending" and the context would end early.
    for (unsigned seed = 1; seed <= 25; ++seed) {
        Rig r;
        const auto lib = makeLibrary(30);
        ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
        std::mt19937 rng(seed);
        std::set<std::string> everHeard;
        r.controller.tick();
        everHeard.insert(r.fake.current());
        for (int step = 0; step < 60 && !r.fake.finished(); ++step) {
            switch (rng() % 4) {
                case 0: r.controller.next(); break;
                case 1: r.controller.previous(); break;
                case 2: r.fake.finishSong(); break;
                default: r.fake.setPosition(static_cast<double>(rng() % 6)); break;
            }
            r.controller.tick();
            if (!r.fake.current().empty()) everHeard.insert(r.fake.current());
        }
        while (!r.fake.finished()) {
            r.fake.finishSong();
            r.controller.tick();
            if (!r.fake.current().empty()) everHeard.insert(r.fake.current());
        }
        EXPECT_EQ(everHeard.size(), lib.size()) << "seed " << seed;
    }
}

TEST(QueueControllerTest, ASongRemovedFromTheLibraryNoLongerPlays) {
    Rig r;
    auto lib = makeLibrary(20);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    r.playThrough(5);
    const std::string gone = lib[3];
    lib.erase(lib.begin() + 3);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    const auto heard = r.playThrough(1000);
    EXPECT_EQ(std::count(heard.begin(), heard.end(), gone), 0);
}

// ------------------------------------------------------------------ repeat

TEST(QueueControllerTest, RepeatOneKeepsPlayingTheSameSong) {
    Rig r;
    const auto lib = makeLibrary(10);
    ASSERT_TRUE(r.controller.playContext("library", lib, 2, false));
    r.controller.tick();
    r.controller.setRepeat(RepeatMode::One);
    r.controller.tick();
    EXPECT_EQ(r.fake.upcomingPaths(), (std::vector<std::string>{lib[2]}));
    for (int i = 0; i < 4; ++i) {
        r.fake.finishSong();
        r.controller.tick();
        EXPECT_EQ(r.fake.current(), lib[2]);
    }
    r.controller.setRepeat(RepeatMode::Off);  // back to the list: continues after the song
    r.controller.tick();
    const auto up = r.fake.upcomingPaths();
    ASSERT_FALSE(up.empty());
    EXPECT_EQ(up.front(), lib[3]);
}

TEST(QueueControllerTest, RepeatAllWrapsAnOrderedContext) {
    Rig r;
    const auto lib = makeLibrary(5);
    r.controller.setRepeat(RepeatMode::All);
    ASSERT_TRUE(r.controller.playContext("library", lib, 3, false));
    const auto heard = r.playThrough(8);
    ASSERT_EQ(heard.size(), 8u);
    const std::vector<std::string> expect{lib[3], lib[4], lib[0], lib[1], lib[2], lib[3], lib[4], lib[0]};
    EXPECT_EQ(heard, expect);
}

TEST(QueueControllerTest, RepeatSettingSurvivesANewContext) {
    Rig r;
    r.controller.setRepeat(RepeatMode::All);
    ASSERT_TRUE(r.controller.playContext("library", makeLibrary(5), 0, false));
    EXPECT_EQ(r.controller.repeat(), RepeatMode::All);
}

// ------------------------------------------------------------------ errors and housekeeping

TEST(QueueControllerTest, NeverAudibleWhenNothingInTheContextCanPlay) {
    Rig r;
    const auto lib = makeLibrary(3);
    for (const auto& p : lib) r.fake.markUnplayable(p);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    EXPECT_TRUE(r.controller.neverAudible());
}

TEST(QueueControllerTest, NotAnErrorWhenAGoodSongPlayedAndEnded) {
    Rig r;
    ASSERT_TRUE(r.controller.playContext("file:/a.mp3", {"/a.mp3"}, 0, false));
    r.controller.tick();
    r.fake.finishSong();
    EXPECT_TRUE(r.fake.finished());
    EXPECT_FALSE(r.controller.neverAudible());
}

TEST(QueueControllerTest, ABadSongInTheQueueIsSkippedAndPlaybackCarriesOn) {
    Rig r;
    const auto lib = makeLibrary(10);
    r.fake.markUnplayable(lib[1]);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    r.fake.finishSong();
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[2]);
    EXPECT_FALSE(r.controller.neverAudible());
}

TEST(QueueControllerTest, UseDeckIsRefusedWhileAContextRuns) {
    Rig r;
    EXPECT_TRUE(r.controller.useDeck(std::make_unique<ContextDeck>(":memory:", 1)));
    ASSERT_TRUE(r.controller.playContext("library", makeLibrary(5), 0, false));
    EXPECT_FALSE(r.controller.useDeck(std::make_unique<ContextDeck>(":memory:", 1)));
}

TEST(QueueControllerTest, UseDeckKeepsTheRepeatMode) {
    Rig r;
    r.controller.setRepeat(RepeatMode::All);
    ASSERT_TRUE(r.controller.useDeck(std::make_unique<ContextDeck>(":memory:", 1)));
    EXPECT_EQ(r.controller.repeat(), RepeatMode::All);
}

TEST(QueueControllerTest, TheWorkerThreadKeepsTheQueueFilled) {
    Rig r;
    const auto lib = makeLibrary(60);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.startWorker();
    // Let songs end with nobody calling tick(): only the worker observes and tops up.
    for (int i = 0; i < 10; ++i) {
        r.fake.finishSong();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    EXPECT_EQ(r.fake.upcomingPaths().size(), QueueController::kLookahead);
    EXPECT_EQ(r.fake.current(), lib[10]);
    r.controller.stopWorker();
}

TEST(QueueControllerTest, TheWorkerStopsCleanlyAndRestarts) {
    Rig r;
    r.controller.startWorker();
    r.controller.stopWorker();
    r.controller.startWorker();
    r.controller.stopWorker();
    SUCCEED();
}

// ------------------------------------------------------------------ the queue edited by the user

TEST(QueueControllerTest, PlayNextIsHeardNextAndOnlyOnce) {
    Rig r;
    const auto lib = makeLibrary(20);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    r.controller.playNext(lib[15]);
    EXPECT_EQ(r.fake.upcomingPaths().front(), lib[15]);
    r.fake.finishSong();
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[15]);
    r.fake.finishSong();
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[1]);  // the walk carries on where it was
}

TEST(QueueControllerTest, AddToQueueGoesAfterEarlierUserSongsButBeforeTheContext) {
    Rig r;
    const auto lib = makeLibrary(20);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    r.controller.addToQueue(lib[18]);
    r.controller.addToQueue(lib[17]);
    const auto up = r.fake.upcomingPaths();
    ASSERT_GE(up.size(), 4u);
    EXPECT_EQ(up[0], lib[18]);
    EXPECT_EQ(up[1], lib[17]);
    EXPECT_EQ(up[2], lib[1]);
    r.controller.playNext(lib[10]);  // "play next" jumps ahead of the earlier queued songs
    EXPECT_EQ(r.fake.upcomingPaths()[0], lib[10]);
    EXPECT_EQ(r.fake.upcomingPaths()[1], lib[18]);
}

TEST(QueueControllerTest, UserQueuedSongsSurviveShuffleAndRepeatChanges) {
    Rig r;
    const auto lib = makeLibrary(30);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    r.controller.addToQueue(lib[25]);
    r.controller.addToQueue(lib[24]);
    r.controller.setShuffle(true);
    auto up = r.fake.upcomingPaths();
    ASSERT_GE(up.size(), 2u);
    EXPECT_EQ(up[0], lib[25]);
    EXPECT_EQ(up[1], lib[24]);
    r.controller.setRepeat(RepeatMode::All);
    up = r.fake.upcomingPaths();
    EXPECT_EQ(up[0], lib[25]);
    EXPECT_EQ(up[1], lib[24]);
}

TEST(QueueControllerTest, RemovingAShuffledSongFromTheQueueDoesNotStrandTheDeck) {
    Rig r;
    const auto lib = makeLibrary(30);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    r.controller.tick();
    const std::string gone = r.fake.upcomingPaths()[3];
    ASSERT_TRUE(r.controller.removeUpcoming(3));
    const auto heard = r.playThrough(1000);
    EXPECT_EQ(std::count(heard.begin(), heard.end(), gone), 0);
    EXPECT_EQ(heard.size(), 29u);  // everything else plays; the context does not end early
    EXPECT_TRUE(allDistinct(heard));
}

TEST(QueueControllerTest, ASongAlreadyMixedInAheadCannotBeRemoved) {
    Rig r;
    ASSERT_TRUE(r.controller.playContext("library", makeLibrary(10), 0, false));
    r.controller.tick();
    r.fake.setMixedAhead(1);
    EXPECT_FALSE(r.controller.removeUpcoming(0));
    EXPECT_TRUE(r.controller.removeUpcoming(1));
    EXPECT_FALSE(r.controller.removeUpcoming(500));
}

TEST(QueueControllerTest, JumpingAheadSkipsSongsWithoutLosingTheRestOfTheShuffle) {
    Rig r;
    const auto lib = makeLibrary(30);
    ASSERT_TRUE(r.controller.playContext("library", lib, -1, true));
    r.controller.tick();
    const auto up = r.fake.upcomingPaths();
    const std::string target = up[5];
    const std::set<std::string> skipped(up.begin(), up.begin() + 5);
    ASSERT_TRUE(r.controller.jumpToUpcoming(5));
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), target);
    const auto heard = r.playThrough(1000);
    EXPECT_TRUE(allDistinct(heard));
    for (const auto& s : skipped) EXPECT_EQ(std::count(heard.begin(), heard.end(), s), 0) << s;
    EXPECT_EQ(heard.size(), 30u - 1u /*first, heard before the jump*/ - skipped.size());
}

TEST(QueueControllerTest, JumpingAheadPutsTheLeftSongInTheHistory) {
    Rig r;
    const auto lib = makeLibrary(20);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    r.controller.tick();
    ASSERT_TRUE(r.controller.jumpToUpcoming(3));
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[4]);
    EXPECT_TRUE(r.controller.info().hasPrevious);
    ASSERT_TRUE(r.controller.previous());
    r.controller.tick();
    EXPECT_EQ(r.fake.current(), lib[0]);
}

TEST(QueueControllerTest, TheLibraryHearsAboutEveryNewSong) {
    Rig r;
    std::vector<std::string> recorded;
    r.controller.setOnTrackStarted([&](const std::string& p) { recorded.push_back(p); });
    const auto lib = makeLibrary(5);
    ASSERT_TRUE(r.controller.playContext("library", lib, 0, false));
    const auto heard = r.playThrough(100);
    EXPECT_EQ(recorded, heard);
}

// ------------------------------------------------------------------ the sleep timer

namespace {
// A clock the test moves by hand.
struct ManualClock {
    std::chrono::steady_clock::time_point t = std::chrono::steady_clock::time_point{} + std::chrono::hours(10);
    void advance(double seconds) { t += std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds)); }
};

struct SleepRig : Rig {
    SleepRig() {
        controller.setClockForTests([this] { return clock.t; });
        EXPECT_TRUE(controller.playContext("library", makeLibrary(10), 0, false));
        controller.tick();
    }
    ManualClock clock;
};
}  // namespace

TEST(QueueControllerSleepTest, ATimedSleepFadesInTheLastTwentySecondsThenPauses) {
    SleepRig r;
    r.controller.setSleepTimer(std::chrono::minutes(30));
    r.clock.advance(29 * 60);
    r.controller.tick();
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);
    EXPECT_FALSE(r.fake.paused());
    r.clock.advance(50);  // 10 s left: halfway down the fade (squared)
    r.controller.tick();
    EXPECT_NEAR(r.fake.volume(), 0.25f, 0.01f);
    EXPECT_FALSE(r.fake.paused());
    r.clock.advance(5);  // 5 s left
    r.controller.tick();
    EXPECT_NEAR(r.fake.volume(), 0.0625f, 0.01f);
    r.clock.advance(5);  // time is up
    r.controller.tick();
    EXPECT_TRUE(r.fake.paused());
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);  // back at full for the next time the user presses play
    EXPECT_FALSE(r.controller.sleepState().active);
}

TEST(QueueControllerSleepTest, TheStateShowsTheTimeLeft) {
    SleepRig r;
    EXPECT_FALSE(r.controller.sleepState().active);
    r.controller.setSleepTimer(std::chrono::minutes(15));
    r.clock.advance(60);
    const auto s = r.controller.sleepState();
    EXPECT_TRUE(s.active);
    EXPECT_FALSE(s.endOfSong);
    EXPECT_NEAR(s.remainingSeconds, 14 * 60, 1.0);
}

TEST(QueueControllerSleepTest, CancellingDuringTheFadeRestoresTheVolume) {
    SleepRig r;
    r.fake.setVolume(0.8f);
    r.controller.setSleepTimer(std::chrono::seconds(60));
    r.clock.advance(50);  // 10 s left
    r.controller.tick();
    EXPECT_LT(r.fake.volume(), 0.3f);
    r.controller.cancelSleep();
    EXPECT_FLOAT_EQ(r.fake.volume(), 0.8f);
    r.clock.advance(100);
    r.controller.tick();
    EXPECT_FALSE(r.fake.paused());
    EXPECT_FALSE(r.controller.sleepState().active);
}

TEST(QueueControllerSleepTest, ExtendingDuringTheFadeBringsTheSoundBack) {
    SleepRig r;
    r.controller.setSleepTimer(std::chrono::seconds(60));
    r.clock.advance(45);  // 15 s left, fading
    r.controller.tick();
    EXPECT_LT(r.fake.volume(), 1.0f);
    r.controller.extendSleep(std::chrono::minutes(15));
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);
    EXPECT_NEAR(r.controller.sleepState().remainingSeconds, 15 * 60 + 15, 1.0);
    r.clock.advance(20);
    r.controller.tick();
    EXPECT_FALSE(r.fake.paused());
}

TEST(QueueControllerSleepTest, AnEndOfSongTimerFadesAtTheEndOfTheSongAndPauses) {
    SleepRig r;
    r.fake.setDuration(200);
    r.controller.sleepAtEndOfSong();
    r.fake.setPosition(150);
    r.controller.tick();
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);
    EXPECT_TRUE(r.controller.sleepState().endOfSong);
    EXPECT_NEAR(r.controller.sleepState().remainingSeconds, 50, 0.5);
    r.fake.setPosition(185);  // 15 s left
    r.controller.tick();
    EXPECT_NEAR(r.fake.volume(), 0.5625f, 0.01f);
    r.fake.setPosition(199.9);
    r.controller.tick();
    EXPECT_TRUE(r.fake.paused());
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);
}

TEST(QueueControllerSleepTest, SeekingBackDuringAnEndOfSongFadeBringsTheSoundBack) {
    SleepRig r;
    r.controller.sleepAtEndOfSong();
    r.fake.setPosition(190);
    r.controller.tick();
    EXPECT_LT(r.fake.volume(), 0.5f);
    r.fake.setPosition(30);
    r.controller.tick();
    EXPECT_FLOAT_EQ(r.fake.volume(), 1.0f);
    EXPECT_FALSE(r.fake.paused());
}

TEST(QueueControllerSleepTest, ExtendingAnEndOfSongTimerTurnsItIntoATimedOne) {
    SleepRig r;
    r.fake.setDuration(200);
    r.fake.setPosition(100);
    r.controller.sleepAtEndOfSong();
    r.controller.extendSleep(std::chrono::minutes(15));
    const auto s = r.controller.sleepState();
    EXPECT_FALSE(s.endOfSong);
    EXPECT_NEAR(s.remainingSeconds, 100 + 15 * 60, 2.0);
}

TEST(QueueControllerSleepTest, ANewTimerReplacesTheOldOne) {
    SleepRig r;
    r.controller.setSleepTimer(std::chrono::minutes(5));
    r.controller.setSleepTimer(std::chrono::minutes(60));
    EXPECT_NEAR(r.controller.sleepState().remainingSeconds, 3600, 1.0);
    r.controller.setSleepTimer(std::chrono::seconds(0));  // zero cancels
    EXPECT_FALSE(r.controller.sleepState().active);
}

TEST(QueueControllerSleepTest, TheTimerKeepsRunningWhenANewListStarts) {
    SleepRig r;
    r.controller.setSleepTimer(std::chrono::minutes(10));
    ASSERT_TRUE(r.controller.playContext("album:x", makeLibrary(5), 0, false));
    EXPECT_TRUE(r.controller.sleepState().active);
}

TEST(QueueControllerSleepTest, TheWorkerWatchesTheTimerWithNobodyCalling) {
    Rig r;  // real clock
    ASSERT_TRUE(r.controller.playContext("library", makeLibrary(10), 0, false));
    r.controller.setSleepTimer(std::chrono::seconds(1));
    r.controller.startWorker();
    std::this_thread::sleep_for(std::chrono::milliseconds(2300));
    r.controller.stopWorker();
    EXPECT_TRUE(r.fake.paused());
    EXPECT_FALSE(r.controller.sleepState().active);
}

// ------------------------------------------------------------------ resuming after a restore

TEST(QueueControllerTest, ASeekAfterARestoreHappensOnceWhenTheSongBecomesAudible) {
    Rig r;
    const auto lib = makeLibrary(10);
    ASSERT_TRUE(r.controller.playContext("library", lib, 4, false));
    r.controller.seekWhenAudible(lib[4], 42.5);
    r.controller.tick();  // the first song becomes audible
    EXPECT_EQ(r.fake.seeks(), 1);
    r.fake.finishSong();
    r.controller.tick();
    EXPECT_EQ(r.fake.seeks(), 1);  // not repeated for later songs
}

TEST(QueueControllerTest, ASeekAfterARestoreIsDroppedWhenAnotherSongStartsFirst) {
    Rig r;
    const auto lib = makeLibrary(10);
    r.fake.markUnplayable(lib[4]);  // the remembered song cannot be played any more
    ASSERT_TRUE(r.controller.playContext("library", lib, 4, false));
    r.controller.seekWhenAudible(lib[4], 90);
    r.controller.tick();  // lib[5] starts instead
    EXPECT_EQ(r.fake.current(), lib[5]);
    EXPECT_EQ(r.fake.seeks(), 0);  // the position of one song is never applied to another
}
