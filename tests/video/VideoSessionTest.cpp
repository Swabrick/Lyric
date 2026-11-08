// Resume, saving and end-of-file handling around a (fake) video backend.

#include "Lyric/video/VideoSession.hpp"
#include "support/FakeVideoBackend.hpp"
#include <gtest/gtest.h>

using lyric::testing::FakeVideoBackend;
using lyric::video::PlaybackState;
using lyric::video::PlaybackStateStore;
using lyric::video::VideoSession;

namespace {

struct Rig {
    FakeVideoBackend backend;
    PlaybackStateStore store;
    Rig() { EXPECT_TRUE(store.open(":memory:")); }
};

PlaybackState saved(const std::string& path, double pos, double dur = 1000.0) {
    PlaybackState s;
    s.path = path;
    s.positionSeconds = pos;
    s.durationSeconds = dur;
    return s;
}

} // namespace

TEST(VideoSessionTest, AVideoFromSeparateStreamsLoadsBothAndIsRememberedByItsOwnAddress) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    ASSERT_TRUE(session.openStreams("https://www.youtube.com/watch?v=abc", "https://v/video", "https://v/audio", "UA/1.0", 0));
    ASSERT_EQ(r.backend.streamLoads.size(), 1u);
    EXPECT_EQ(r.backend.streamLoads[0].video, "https://v/video");
    EXPECT_EQ(r.backend.streamLoads[0].audio, "https://v/audio");
    EXPECT_EQ(r.backend.streamLoads[0].userAgent, "UA/1.0");
    EXPECT_EQ(session.path(), "https://www.youtube.com/watch?v=abc") << "resume is keyed by the video's own address, not by a temporary link";
}

TEST(VideoSessionTest, AVideoFromStreamsResumesWhereItStopped) {
    Rig r;
    r.store.save(saved("https://www.youtube.com/watch?v=abc", 421.0));
    VideoSession session(r.backend, &r.store);
    ASSERT_TRUE(session.openStreams("https://www.youtube.com/watch?v=abc", "https://v/video", "https://v/audio", "", 0));
    session.tick(100);
    ASSERT_EQ(r.backend.seeks.size(), 1u);
    EXPECT_DOUBLE_EQ(r.backend.seeks[0].first, 421.0);
}

TEST(VideoSessionTest, AStreamsLoadTheBackendRefusesFails) {
    Rig r;
    r.backend.refuseLoads = true;
    VideoSession session(r.backend, &r.store);
    EXPECT_FALSE(session.openStreams("x", "v", "a", "", 0));
    EXPECT_FALSE(session.active());
}

TEST(VideoSessionTest, OpeningAnUnseenFileStartsFromTheBeginning) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    ASSERT_TRUE(session.open("a.mkv", 0));
    session.tick(100);
    EXPECT_TRUE(r.backend.seeks.empty());
    EXPECT_EQ(session.resumedFrom(), 0.0);
}

TEST(VideoSessionTest, AFileWatchedBeforeResumesWhereItStopped) {
    Rig r;
    r.store.save(saved("a.mkv", 842.5));
    VideoSession session(r.backend, &r.store);
    ASSERT_TRUE(session.open("a.mkv", 0));
    session.tick(100);
    ASSERT_EQ(r.backend.seeks.size(), 1u);
    EXPECT_DOUBLE_EQ(r.backend.seeks[0].first, 842.5);
    EXPECT_FALSE(r.backend.seeks[0].second) << "an absolute seek";
    EXPECT_DOUBLE_EQ(session.resumedFrom(), 842.5);
}

TEST(VideoSessionTest, TheResumeSeekWaitsUntilTheFileReportsALength) {
    Rig r;
    r.backend.durationOnLoad = 0.0;  // still loading
    r.store.save(saved("a.mkv", 300));
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    EXPECT_TRUE(r.backend.seeks.empty());
    r.backend.durationOnLoad = 0.0;
}

TEST(VideoSessionTest, TinyPositionsAreNotResumed) {
    Rig r;
    r.store.save(saved("a.mkv", 4.0));
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    EXPECT_TRUE(r.backend.seeks.empty());
}

TEST(VideoSessionTest, TheCreditsAreNotResumed) {
    Rig r;
    r.store.save(saved("a.mkv", 985.0, 1000.0));  // within 30 s of the end
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    EXPECT_TRUE(r.backend.seeks.empty());
}

TEST(VideoSessionTest, SavedTracksAndSubtitleDelayAreRestored) {
    Rig r;
    PlaybackState s = saved("a.mkv", 100);
    s.audioTrackId = 3;
    s.subtitleTrackId = 2;
    s.subtitleDelaySeconds = -0.25;
    r.store.save(s);
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    EXPECT_EQ(r.backend.audioTrack(), 3);
    EXPECT_EQ(r.backend.subtitleTrack(), 2);
    EXPECT_DOUBLE_EQ(r.backend.subtitleDelay(), -0.25);
}

TEST(VideoSessionTest, ThePositionIsSavedPeriodically) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(50.0);
    session.tick(1000);            // too soon
    EXPECT_FALSE(r.store.load("a.mkv").has_value());
    session.tick(3500);            // interval passed
    const auto state = r.store.load("a.mkv");
    ASSERT_TRUE(state.has_value());
    EXPECT_DOUBLE_EQ(state->positionSeconds, 50.0);
    EXPECT_DOUBLE_EQ(state->durationSeconds, 600.0);
}

TEST(VideoSessionTest, ClosingSavesTheLatestPosition) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(123.0);
    session.tick(200);
    session.close();
    EXPECT_DOUBLE_EQ(r.store.load("a.mkv")->positionSeconds, 123.0);
    EXPECT_TRUE(r.backend.stopped);
    EXPECT_FALSE(session.active());
}

TEST(VideoSessionTest, ClosingBeforeTheFileHasLoadedDoesNotOverwriteTheOldPositionWithZero) {
    Rig r;
    r.store.save(saved("a.mkv", 500));
    r.backend.durationOnLoad = 0.0;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    session.close();
    EXPECT_DOUBLE_EQ(r.store.load("a.mkv")->positionSeconds, 500.0);
}

TEST(VideoSessionTest, PlayingToTheEndIsReportedOnceAndForgetsThePosition) {
    Rig r;
    r.store.save(saved("a.mkv", 500));
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(90.0);
    r.backend.finish();
    EXPECT_TRUE(session.tick(200));
    EXPECT_FALSE(session.tick(300));
    EXPECT_FALSE(r.store.load("a.mkv").has_value()) << "next time it plays from the start";
}

TEST(VideoSessionTest, ChoosingATrackIsRememberedImmediately) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(40.0);
    session.tick(150);
    session.selectAudio(2);
    session.selectSubtitle(4);
    const auto state = r.store.load("a.mkv");
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->audioTrackId, 2);
    EXPECT_EQ(state->subtitleTrackId, 4);
}

TEST(VideoSessionTest, SubtitleDelayMovesInFiftyMillisecondStepsAndIsSaved) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(30.0);
    session.tick(150);
    session.adjustSubtitleDelay(0.1);
    session.adjustSubtitleDelay(0.1);
    session.adjustSubtitleDelay(-0.05);
    EXPECT_DOUBLE_EQ(r.backend.subtitleDelay(), 0.15);
    EXPECT_DOUBLE_EQ(r.store.load("a.mkv")->subtitleDelaySeconds, 0.15);
    session.setSubtitleDelay(500.0);
    EXPECT_DOUBLE_EQ(r.backend.subtitleDelay(), 60.0) << "clamped";
}

TEST(VideoSessionTest, AFileTheBackendRefusesLeavesNoActiveSession) {
    Rig r;
    r.backend.refuseLoads = true;
    VideoSession session(r.backend, &r.store);
    EXPECT_FALSE(session.open("bad.mkv", 0));
    EXPECT_FALSE(session.active());
    EXPECT_FALSE(session.tick(100));
}

TEST(VideoSessionTest, OpeningASecondFileSavesTheFirstOne) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(77.0);
    session.tick(200);
    session.open("b.mkv", 300);
    EXPECT_DOUBLE_EQ(r.store.load("a.mkv")->positionSeconds, 77.0);
    EXPECT_EQ(session.path(), "b.mkv");
}

TEST(VideoSessionTest, WorksWithoutAStore) {
    FakeVideoBackend backend;
    VideoSession session(backend, nullptr);
    ASSERT_TRUE(session.open("a.mkv", 0));
    session.tick(100);
    session.selectAudio(2);
    backend.finish();
    EXPECT_TRUE(session.tick(200));
}

TEST(VideoSessionTest, ResumePointRulesAreAPureFunction) {
    VideoSession::Options o;
    EXPECT_FALSE(VideoSession::resumePointFor(saved("x", 5.0), o).has_value());
    EXPECT_EQ(VideoSession::resumePointFor(saved("x", 50.0), o), 50.0);
    EXPECT_FALSE(VideoSession::resumePointFor(saved("x", 975.0, 1000.0), o).has_value());
    EXPECT_EQ(VideoSession::resumePointFor(saved("x", 975.0, 0.0), o), 975.0) << "unknown length: resume anyway";
}

TEST(VideoSessionTest, ASeekRightBeforeClosingIsWhatGetsSaved) {
    Rig r;
    VideoSession session(r.backend, &r.store);
    session.open("a.mkv", 0);
    session.tick(100);
    r.backend.advance(100.0);
    session.tick(200);
    r.backend.seek(250.0, false);  // no tick in between
    session.close();
    EXPECT_DOUBLE_EQ(r.store.load("a.mkv")->positionSeconds, 250.0);
}
