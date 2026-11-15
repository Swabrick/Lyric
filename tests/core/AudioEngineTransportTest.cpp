// Tests for the transport side of AudioEngine: pause, volume, seek, skip,
// playNow, and the snapshot()/copyRecentAudio() views the UI polls.
//
// These use a RecordingSink throttled to a multiple of real time so the
// engine stays "mid-song" long enough to be interrupted, and they wait on
// conditions (with generous timeouts) rather than fixed sleeps.

#include "Lyric/core/AudioEngine.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using lyric::core::AudioEngine;
using lyric::core::TransportSnapshot;
using lyric::testing::RecordingSink;
using State = lyric::core::TransportSnapshot::State;

namespace {

namespace fs = std::filesystem;

constexpr int kRate = 8000;
// 400 samples/ms = 50x real time for 8 kHz mono: fast, but slow enough that
// a 10 s song is still playing when the test interrupts it.
constexpr int kFastDevice = 400;
// Real time: for tests that need to watch position advance.
constexpr int kRealtimeDevice = 8;

std::string writeTone(const std::string& name, double frequency, double seconds, double amplitude = 0.5) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(
        path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(frequency, amplitude, kRate, seconds, 1),
                                           kRate, 1));
    return path.string();
}

std::string writeTwoTones(const std::string& name, double firstSeconds, double secondSeconds) {
    auto samples = lyric::testing::makeSineSamples(440.0, 0.5, kRate, firstSeconds, 1);
    const auto second = lyric::testing::makeSineSamples(880.0, 0.5, kRate, secondSeconds, 1);
    samples.insert(samples.end(), second.begin(), second.end());
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(samples, kRate, 1));
    return path.string();
}

bool waitUntil(const std::function<bool()>& condition, double timeoutSeconds = 20.0) {
    const auto begin = std::chrono::steady_clock::now();
    while (!condition()) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > timeoutSeconds) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

int zeroCrossings(const std::vector<float>& samples, std::size_t from, std::size_t to) {
    int count = 0;
    for (std::size_t i = from + 1; i < to && i < samples.size(); ++i) {
        if ((samples[i - 1] < 0.0f) != (samples[i] < 0.0f)) {
            ++count;
        }
    }
    return count;
}

// An engine wired to a recording sink, with direct access to both.
struct Rig {
    RecordingSink* sink = nullptr;
    std::unique_ptr<AudioEngine> engine;

    explicit Rig(int deviceSamplesPerMs) {
        auto owned = std::make_unique<RecordingSink>(deviceSamplesPerMs);
        sink = owned.get();
        engine = std::make_unique<AudioEngine>(std::move(owned));
        EXPECT_TRUE(engine->prepare(kRate, 1));
    }
};

} // namespace

TEST(AudioEngineTransportTest, SnapshotIsIdleBeforeStart) {
    Rig rig(kFastDevice);
    const TransportSnapshot snap = rig.engine->snapshot();
    EXPECT_EQ(snap.state, State::Idle);
    EXPECT_TRUE(snap.trackPath.empty());
    EXPECT_EQ(snap.trackSerial, 0u);
}

TEST(AudioEngineTransportTest, SnapshotNeverRegressesWhileTheEngineIsBusyProducing) {
    // Regression for a race seen on Windows: the snapshot worked out "how much
    // has been heard" from two counters read an instant apart. If the engine
    // pushed between the reads, the answer briefly went BACKWARDS, so a track
    // that had just become audible looked "not started" again: the title blinked
    // empty and the position jumped. Poll as fast as possible while the engine
    // is producing flat out and demand a monotonic, never-empty picture.
    const auto a = writeTone("lyric_tr_mono_a.wav", 440.0, 4.0);
    const auto b = writeTone("lyric_tr_mono_b.wav", 660.0, 4.0);
    const auto c = writeTone("lyric_tr_mono_c.wav", 880.0, 4.0);
    Rig rig(kFastDevice);
    rig.engine->setCrossfadeDuration(0.5);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    rig.engine->enqueue(c);
    ASSERT_TRUE(rig.engine->start());

    std::uint64_t lastSerial = 0;
    double lastPosition = 0.0;
    int regressions = 0;
    int blanks = 0;
    long polls = 0;
    const auto begin = std::chrono::steady_clock::now();
    for (;;) {
        const TransportSnapshot snap = rig.engine->snapshot();
        ++polls;
        if (snap.trackSerial < lastSerial) {
            ++regressions;
        }
        if (lastSerial != 0 && (snap.trackSerial == 0 || snap.trackPath.empty())) {
            ++blanks;
        }
        if (snap.trackSerial == lastSerial && snap.positionSeconds + 1e-9 < lastPosition) {
            ++regressions;
        }
        lastSerial = std::max(lastSerial, snap.trackSerial);
        lastPosition = snap.trackSerial == lastSerial ? snap.positionSeconds : 0.0;
        if (snap.state == State::Finished ||
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > 30.0) {
            break;
        }
    }
    rig.engine->stop();

    EXPECT_EQ(lastSerial, 3u) << "all three tracks should have been heard";
    EXPECT_EQ(regressions, 0) << "serial or position went backwards (" << polls << " polls)";
    EXPECT_EQ(blanks, 0) << "the track path/serial blanked after a track had been shown (" << polls << " polls)";
    fs::remove(a);
    fs::remove(b);
    fs::remove(c);
}

TEST(AudioEngineTransportTest, SnapshotReportsTrackPositionAndDurationWhilePlaying) {
    const auto a = writeTone("lyric_tr_snap.wav", 440.0, 6.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds > 0.5; }));
    const TransportSnapshot snap = rig.engine->snapshot();
    EXPECT_EQ(snap.state, State::Playing);
    EXPECT_EQ(snap.trackPath, a);
    EXPECT_EQ(snap.trackSerial, 1u);
    EXPECT_NEAR(snap.durationSeconds, 6.0, 0.01);
    // Position tracks what has been "heard", not what has been decoded: at
    // real-time speed after about half a second it must be nowhere near the
    // 5 s the engine has already buffered.
    EXPECT_LT(snap.positionSeconds, 2.0);

    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, FinishesAndReportsFinishedOnceEverythingHasBeenHeard) {
    const auto a = writeTone("lyric_tr_finish.wav", 440.0, 2.0);
    Rig rig(kFastDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    EXPECT_NEAR(rig.engine->snapshot().positionSeconds, 2.0, 0.05);
    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, TrackChangeBecomesVisibleWhenTheNewTrackIsAudibleNotWhenItIsDecoded) {
    // A (3 s) then B (3 s) with a 1 s crossfade: B enters at 2 s of output
    // and is the dominant track from 2.5 s. The snapshot must flip to B at
    // that audible moment, with B's position about 0.5 s - even though the
    // engine decoded B within milliseconds of starting.
    const auto a = writeTone("lyric_tr_a.wav", 440.0, 3.0);
    const auto b = writeTone("lyric_tr_b.wav", 880.0, 3.0);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(1.0);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    ASSERT_TRUE(rig.engine->start());

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 1; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, a);

    TransportSnapshot flipped;
    ASSERT_TRUE(waitUntil([&] {
        flipped = rig.engine->snapshot();
        return flipped.trackSerial == 2;
    }));
    EXPECT_EQ(flipped.trackPath, b);
    EXPECT_NEAR(flipped.positionSeconds, 0.5, 0.15);
    EXPECT_NEAR(flipped.durationSeconds, 3.0, 0.01);

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, PauseStopsConsumptionAndFreezesPositionThenResumeContinues) {
    const auto a = writeTone("lyric_tr_pause.wav", 440.0, 8.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 800; }));

    rig.engine->pause();
    EXPECT_TRUE(rig.engine->isPaused());
    std::this_thread::sleep_for(std::chrono::milliseconds(60));  // let any in-flight sample land
    const std::size_t frozenCount = rig.sink->recordedCount();
    const double frozenPosition = rig.engine->snapshot().positionSeconds;
    EXPECT_EQ(rig.engine->snapshot().state, State::Paused);

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(rig.sink->recordedCount(), frozenCount);
    EXPECT_DOUBLE_EQ(rig.engine->snapshot().positionSeconds, frozenPosition);

    rig.engine->resume();
    EXPECT_FALSE(rig.engine->isPaused());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > frozenCount + 400; }));
    EXPECT_GT(rig.engine->snapshot().positionSeconds, frozenPosition);

    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, VolumeScalesTheOutputAndIsClamped) {
    const auto a = writeTone("lyric_tr_vol.wav", 440.0, 3.0, 0.8);
    Rig rig(kFastDevice);
    rig.engine->setVolume(0.25f);
    EXPECT_FLOAT_EQ(rig.engine->volume(), 0.25f);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();

    float peak = 0.0f;
    for (float s : rig.sink->samples()) {
        peak = std::max(peak, std::abs(s));
    }
    EXPECT_NEAR(peak, 0.2f, 0.01f);  // 0.8 * 0.25

    rig.engine->setVolume(7.0f);
    EXPECT_FLOAT_EQ(rig.engine->volume(), 1.0f);
    rig.engine->setVolume(-1.0f);
    EXPECT_FLOAT_EQ(rig.engine->volume(), 0.0f);
    fs::remove(a);
}

TEST(AudioEngineTransportTest, SeekJumpsToTheTargetAndDiscardsTheBufferedAudio) {
    // 2 s of 440 Hz then 2 s of 880 Hz. Seek to 3 s: everything heard after
    // the jump must be the 880 Hz half, and the 5 s the engine had queued
    // from the old position must not leak out.
    const auto a = writeTwoTones("lyric_tr_seek.wav", 2.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 600; }));
    const auto serialBefore = rig.engine->snapshot().trackSerial;

    ASSERT_TRUE(rig.engine->seek(3.0));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds >= 2.99; }));
    const TransportSnapshot after = rig.engine->snapshot();
    EXPECT_LT(after.positionSeconds, 3.5);
    EXPECT_EQ(after.trackSerial, serialBefore) << "a seek is not a track change";

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();

    const auto& heard = rig.sink->samples();
    ASSERT_GT(heard.size(), 8000u);
    // The final second is the 880 Hz half: ~1760 zero crossings across 8000 samples.
    EXPECT_NEAR(zeroCrossings(heard, heard.size() - 8000, heard.size()), 1760, 25);
    // And the old position's queued audio (up to ~4 s more of 440 Hz) was dropped:
    // what we heard is the short pre-seek stretch plus the final 1 s, not the 4 s file.
    EXPECT_LT(heard.size(), 8000u + 8000u * 2u);
    fs::remove(a);
}

TEST(AudioEngineTransportTest, SeekWorksWhilePaused) {
    const auto a = writeTwoTones("lyric_tr_seekpaused.wav", 3.0, 3.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 600; }));

    rig.engine->pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    ASSERT_TRUE(rig.engine->seek(4.0));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds >= 3.99; }));
    EXPECT_EQ(rig.engine->snapshot().state, State::Paused);
    EXPECT_NEAR(rig.engine->snapshot().positionSeconds, 4.0, 0.1);

    const std::size_t countWhilePaused = rig.sink->recordedCount();
    rig.engine->resume();
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > countWhilePaused + 400; }));
    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, SeekPastTheEndIsClampedToTheTrack) {
    const auto a = writeTone("lyric_tr_seekend.wav", 440.0, 3.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));

    ASSERT_TRUE(rig.engine->seek(500.0));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    EXPECT_NEAR(rig.engine->snapshot().positionSeconds, 3.0, 0.1);
    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, SeekAndSkipAreRejectedWhenNothingIsRunning) {
    Rig rig(kFastDevice);
    EXPECT_FALSE(rig.engine->seek(1.0));
    EXPECT_FALSE(rig.engine->skipToNext());
}

// Note: at 8 kHz mono the engine has already mixed all of A and B into the
// output buffer by the time the skip arrives, so this also covers "skip when
// the next track was pre-mixed" - it must play B, not discard it with A's tail.
TEST(AudioEngineTransportTest, SkipToNextCutsToTheNextTrackImmediately) {
    const auto a = writeTone("lyric_tr_skip_a.wav", 440.0, 10.0);
    const auto b = writeTone("lyric_tr_skip_b.wav", 880.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));

    ASSERT_TRUE(rig.engine->skipToNext());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 2; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, b);
    EXPECT_LT(rig.engine->snapshot().positionSeconds, 0.3);
    EXPECT_TRUE(rig.engine->queuedPaths().empty());

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    // A's 10 s were not played out: we heard well under A + B.
    EXPECT_LT(rig.sink->samples().size(), static_cast<std::size_t>(kRate * 6));
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, SeekInATrackWhoseSuccessorIsAlreadyMixedIntoTheBufferStillPlaysTheSuccessorAfterwards) {
    // Regression: the engine runs seconds ahead of the speakers, so while A is
    // still audible, B may already have been crossfaded into the output buffer.
    // A seek in A throws that buffer away; B must go back in the queue rather
    // than vanish, and the seek must land in A, not in whatever the producer
    // happens to be decoding.
    const auto a = writeTone("lyric_tr_ahead_a.wav", 440.0, 6.0);
    const auto b = writeTone("lyric_tr_ahead_b.wav", 880.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(1.0);
    // The engine now mixes only ~150 ms ahead of the speakers by default (so EQ/bass changes are heard at once).
    // This test is about the case where it IS far ahead, so ask for a deep queue.
    rig.engine->setOutputQueueMs(30000);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));
    // At 8 kHz mono a 30 s queue is far more than the tracks, so the engine soon
    // pulls B out of the queue and mixes it in while A is still near its start.
    // Wait for that rather than assuming it has happened (a slow or
    // sanitizer-instrumented build gets there later).
    ASSERT_TRUE(waitUntil([&] { return rig.engine->queuedPaths().empty(); }));
    ASSERT_LT(rig.engine->snapshot().positionSeconds, 2.0);

    ASSERT_TRUE(rig.engine->seek(4.0));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds >= 3.99; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, a);
    EXPECT_EQ(rig.engine->snapshot().trackSerial, 1u);

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 2; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, b);
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, SkippingTheLastTrackFinishesPlayback) {
    const auto a = writeTone("lyric_tr_skiplast.wav", 440.0, 10.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));

    ASSERT_TRUE(rig.engine->skipToNext());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, SkipDuringACrossfadeHandsOverToTheIncomingTrack) {
    const auto a = writeTone("lyric_tr_fadeskip_a.wav", 440.0, 4.0);
    const auto b = writeTone("lyric_tr_fadeskip_b.wav", 880.0, 4.0);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(2.0);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    ASSERT_TRUE(rig.engine->start());

    // The fade starts at 2 s of output; skip shortly after the engine has begun it.
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds > 2.1; }));
    ASSERT_TRUE(rig.engine->skipToNext());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 2; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, b);
    EXPECT_LT(rig.engine->snapshot().positionSeconds, 1.0);

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, PlayNowInterruptsAndThenResumesTheQueue) {
    const auto a = writeTone("lyric_tr_now_a.wav", 440.0, 10.0);
    const auto b = writeTone("lyric_tr_now_b.wav", 660.0, 2.0);
    const auto c = writeTone("lyric_tr_now_c.wav", 880.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));

    ASSERT_TRUE(rig.engine->playNow(c));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 2; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, c);

    // c plays, then b - the track that had been next before the interruption.
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackSerial == 3; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, b);

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
    fs::remove(c);
}

TEST(AudioEngineTransportTest, UpcomingIncludesTracksAlreadyMixedInAheadOfTheSpeakers) {
    // queuedPaths() would be empty here (the engine has pulled B and C out of
    // the queue and mixed them in), but the user still sees them as "up next".
    const auto a = writeTone("lyric_tr_up_a.wav", 440.0, 8.0);
    const auto b = writeTone("lyric_tr_up_b.wav", 660.0, 2.0);
    const auto c = writeTone("lyric_tr_up_c.wav", 880.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(1.0);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    rig.engine->enqueue(c);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));

    ASSERT_TRUE(waitUntil([&] { return rig.engine->upcomingPaths().size() == 2; }));
    EXPECT_EQ(rig.engine->upcomingPaths(), (std::vector<std::string>{b, c}));
    EXPECT_EQ(rig.engine->snapshot().trackPath, a);

    ASSERT_TRUE(rig.engine->skipToNext());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == b; }));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->upcomingPaths() == std::vector<std::string>{c}; }));

    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
    fs::remove(c);
}

TEST(AudioEngineTransportTest, ATrackEnqueuedAfterTheLastOneWasProducedStillPlaysGaplessly) {
    // A is short enough to be fully produced almost at once; B is enqueued
    // while A is still being heard, after the engine has nothing left to decode.
    const auto a = writeTone("lyric_tr_late_a.wav", 440.0, 4.0);
    const auto b = writeTone("lyric_tr_late_b.wav", 880.0, 1.5);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(0.25);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));  // let the producer finish A

    rig.engine->enqueue(b);
    EXPECT_TRUE(waitUntil([&] { return rig.engine->upcomingPaths() == std::vector<std::string>{b}; }));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == b; }));
    EXPECT_EQ(rig.engine->snapshot().trackSerial, 2u);
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    EXPECT_NEAR(rig.engine->snapshot().positionSeconds, 1.5, 0.1);

    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, PlayOrderReplacesEverythingIncludingTracksAlreadyMixedAhead) {
    // A is playing; B and C are already mixed in behind it. "Play [X, A]" must
    // drop B and C entirely (they are not duplicated or resurrected) and play
    // exactly X then A.
    const auto a = writeTone("lyric_tr_ord_a.wav", 440.0, 10.0);
    const auto b = writeTone("lyric_tr_ord_b.wav", 660.0, 2.0);
    const auto c = writeTone("lyric_tr_ord_c.wav", 770.0, 2.0);
    const auto x = writeTone("lyric_tr_ord_x.wav", 880.0, 1.5);
    Rig rig(kRealtimeDevice);
    rig.engine->setCrossfadeDuration(1.0);
    rig.engine->enqueue(a);
    rig.engine->enqueue(b);
    rig.engine->enqueue(c);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->upcomingPaths().size() == 2; }));

    ASSERT_TRUE(rig.engine->playOrder({x, a}));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == x; }));
    EXPECT_EQ(rig.engine->snapshot().trackSerial, 2u);
    EXPECT_EQ(rig.engine->upcomingPaths(), std::vector<std::string>{a});

    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == a; }));
    EXPECT_EQ(rig.engine->snapshot().trackSerial, 3u);
    EXPECT_LT(rig.engine->snapshot().positionSeconds, 1.0);  // A restarted from its beginning
    EXPECT_TRUE(rig.engine->upcomingPaths().empty());

    rig.engine->stop();
    for (const auto& f : {a, b, c, x}) {
        fs::remove(f);
    }
}

TEST(AudioEngineTransportTest, PlayOrderStartsTheEngineWhenIdleAndAnEmptyOrderStopsPlayback) {
    const auto a = writeTone("lyric_tr_ord2_a.wav", 440.0, 1.0);
    const auto b = writeTone("lyric_tr_ord2_b.wav", 880.0, 1.0);
    Rig rig(kFastDevice);
    rig.engine->setCrossfadeDuration(0.25);  // these clips are shorter than the 3 s default fade

    ASSERT_TRUE(rig.engine->playOrder({a, b}));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == b; }));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));

    ASSERT_TRUE(rig.engine->playOrder({a}));  // after a finished run
    ASSERT_TRUE(waitUntil([&] {
        const auto snap = rig.engine->snapshot();
        return snap.state == State::Finished && snap.trackPath == a;
    }));

    Rig slow(kRealtimeDevice);
    const auto longTrack = writeTone("lyric_tr_ord2_long.wav", 440.0, 10.0);
    ASSERT_TRUE(slow.engine->playOrder({longTrack}));
    ASSERT_TRUE(waitUntil([&] { return slow.sink->recordedCount() > 400; }));
    ASSERT_TRUE(slow.engine->playOrder({}));
    ASSERT_TRUE(waitUntil([&] { return slow.engine->snapshot().state == State::Finished; }));

    rig.engine->stop();
    slow.engine->stop();
    for (const auto& f : {a, b, longTrack}) {
        fs::remove(f);
    }
}

TEST(AudioEngineTransportTest, PlayNowStartsTheEngineWhenIdleAndWhenPreviousRunHasFinished) {
    const auto a = writeTone("lyric_tr_idle_a.wav", 440.0, 1.0);
    const auto b = writeTone("lyric_tr_idle_b.wav", 880.0, 1.0);
    Rig rig(kFastDevice);

    ASSERT_TRUE(rig.engine->playNow(a));
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == State::Finished; }));
    EXPECT_EQ(rig.engine->snapshot().trackPath, a);

    // After a finished run it must start again, and the old run's audio must not leak in.
    ASSERT_TRUE(rig.engine->playNow(b));
    ASSERT_TRUE(waitUntil([&] {
        const auto snap = rig.engine->snapshot();
        return snap.state == State::Finished && snap.trackPath == b;
    }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, PlayNowResumesIfPaused) {
    const auto a = writeTone("lyric_tr_nowpaused_a.wav", 440.0, 5.0);
    const auto b = writeTone("lyric_tr_nowpaused_b.wav", 880.0, 2.0);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > 400; }));
    rig.engine->pause();

    ASSERT_TRUE(rig.engine->playNow(b));
    EXPECT_FALSE(rig.engine->isPaused());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().trackPath == b; }));
    rig.engine->stop();
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTransportTest, RecentAudioIsTheAudibleSignalAndFreezesWhilePaused) {
    const auto a = writeTone("lyric_tr_pcm.wav", 440.0, 8.0, 0.5);
    Rig rig(kRealtimeDevice);
    rig.engine->enqueue(a);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().positionSeconds > 0.6; }));

    std::vector<float> window(1024);
    EXPECT_EQ(rig.engine->copyRecentAudio(window.data(), window.size()), window.size());
    float peak = 0.0f;
    for (float s : window) {
        peak = std::max(peak, std::abs(s));
    }
    EXPECT_NEAR(peak, 0.5f, 0.02f);
    // 1024 samples at 8 kHz of 440 Hz = 0.128 s -> about 112 zero crossings.
    EXPECT_NEAR(zeroCrossings(window, 0, window.size()), 112, 4);

    rig.engine->pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    std::vector<float> first(512);
    std::vector<float> second(512);
    rig.engine->copyRecentAudio(first.data(), first.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    rig.engine->copyRecentAudio(second.data(), second.size());
    EXPECT_EQ(first, second);

    rig.engine->stop();
    fs::remove(a);
}

TEST(AudioEngineTransportTest, RecentAudioIsZeroPaddedBeforeEnoughHasPlayed) {
    Rig rig(kFastDevice);
    std::vector<float> window(256, 9.0f);
    EXPECT_EQ(rig.engine->copyRecentAudio(window.data(), window.size()), 0u);
    EXPECT_TRUE(std::all_of(window.begin(), window.end(), [](float s) { return s == 0.0f; }));
}
