#include "Lyric/core/ListeningLog.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace lyric::core;

namespace {
constexpr std::int64_t kDay = 86400;
constexpr std::int64_t kNow = 1800000000;

PlayRecord play(const std::string& id, const std::string& artist, std::int64_t when, double fraction = 1.0, const std::string& genre = "") {
    PlayRecord r;
    r.id = id;
    r.title = "T " + id;
    r.artist = artist;
    r.genre = genre;
    r.when = when;
    r.fraction = fraction;
    return r;
}
}  // namespace

TEST(ListeningLogTest, FinishedSongsCountMoreThanSkippedOnes) {
    EXPECT_GT(ListeningLog::weight(play("a", "x", kNow, 1.0), kNow), ListeningLog::weight(play("a", "x", kNow, 0.4), kNow));
    EXPECT_GT(ListeningLog::weight(play("a", "x", kNow, 0.4), kNow), ListeningLog::weight(play("a", "x", kNow, 0.05), kNow));
}

TEST(ListeningLogTest, OldPlaysFadeByHalfEveryThreeWeeks) {
    const double fresh = ListeningLog::weight(play("a", "x", kNow), kNow);
    const double old = ListeningLog::weight(play("a", "x", kNow - 21 * kDay), kNow);
    EXPECT_NEAR(old, fresh / 2.0, 1e-9);
}

TEST(ListeningLogTest, TopArtistsFollowWhatIsPlayedAndFinished) {
    ListeningLog log;
    for (int i = 0; i < 3; ++i) log.add(play("s" + std::to_string(i), "Burna Boy", kNow - i * kDay));
    log.add(play("p1", "Adele", kNow - kDay));
    for (int i = 0; i < 5; ++i) log.add(play("k" + std::to_string(i), "Skipped Band", kNow - i * kDay, 0.02));
    const auto top = log.topArtists(kNow, 3);
    ASSERT_EQ(top.size(), 3u);
    EXPECT_EQ(top[0].name, "Burna Boy");
    EXPECT_EQ(top[1].name, "Adele");
    EXPECT_EQ(top[2].name, "Skipped Band") << "five skips are worth less than one full listen";
}

TEST(ListeningLogTest, ArtistsAreMatchedWithoutRegardToCaseOrSpaces) {
    ListeningLog log;
    log.add(play("a", "Burna Boy", kNow));
    log.add(play("b", "  burna   boy ", kNow));
    EXPECT_EQ(log.topArtists(kNow, 5).size(), 1u);
}

TEST(ListeningLogTest, RecentsAreDistinctAndNewestFirst) {
    ListeningLog log;
    log.add(play("a", "x", kNow - 5 * kDay));
    log.add(play("b", "x", kNow - 4 * kDay));
    log.add(play("a", "x", kNow - 1 * kDay));
    const auto recents = log.recents(10);
    ASSERT_EQ(recents.size(), 2u);
    EXPECT_EQ(recents[0].id, "a");
    EXPECT_EQ(recents[1].id, "b");
    EXPECT_EQ(log.recents(1).size(), 1u);
    EXPECT_EQ(log.timesPlayed("a"), 2u);
}

TEST(ListeningLogTest, LaterUpdatesFillInWhatTheAnalyzerFinds) {
    ListeningLog log;
    const auto i = log.add(play("a", "x", kNow, 0.0));
    log.setFraction(i, 0.9);
    log.setAnalysis(i, 123.0, 0.7);
    log.setGenre(i, "Pop");
    EXPECT_DOUBLE_EQ(log.records()[i].fraction, 0.9);
    EXPECT_DOUBLE_EQ(log.records()[i].bpm, 123.0);
    EXPECT_EQ(log.records()[i].genre, "Pop");
    log.setFraction(99, 1.0);  // out of range: ignored
    EXPECT_EQ(log.topGenres(kNow, 3).front().name, "Pop");
}

TEST(ListeningLogTest, TheOldestEntriesFallOffAtTheLimit) {
    ListeningLog log(3);
    for (int i = 0; i < 5; ++i) log.add(play("s" + std::to_string(i), "x", kNow + i));
    ASSERT_EQ(log.size(), 3u);
    EXPECT_EQ(log.records().front().id, "s2");
}

TEST(ListeningLogTest, SavingAndLoadingKeepsEverythingEvenOddText) {
    const auto path = (std::filesystem::temp_directory_path() / "lyric_listening_log_test.txt").string();
    ListeningLog log;
    PlayRecord r = play("yt://abc", "Beyonc\xC3\xA9\tTabs", kNow, 0.75, "R&B");
    r.title = "Line\nbreak";
    r.online = true;
    r.bpm = 98.5;
    r.energy = 0.62;
    log.add(r);
    log.add(play("C:/music/a.mp3", "Local", kNow - 10));
    ASSERT_TRUE(log.save(path));
    ListeningLog back;
    ASSERT_TRUE(back.load(path));
    ASSERT_EQ(back.size(), 2u);
    EXPECT_EQ(back.records()[0].id, "yt://abc");
    EXPECT_TRUE(back.records()[0].online);
    EXPECT_NEAR(back.records()[0].fraction, 0.75, 1e-9);
    EXPECT_NEAR(back.records()[0].bpm, 98.5, 1e-9);
    EXPECT_EQ(back.records()[0].genre, "R&B");
    EXPECT_EQ(back.records()[0].artist, "Beyonc\xC3\xA9 Tabs") << "a tab inside text becomes a space instead of breaking the file";
    EXPECT_EQ(back.records()[0].title, "Line break");
    std::remove(path.c_str());
}

TEST(ListeningLogTest, ADamagedLineIsSkippedNotTheFile) {
    const auto path = (std::filesystem::temp_directory_path() / "lyric_listening_log_bad.txt").string();
    {
        std::ofstream out(path, std::ios::binary);
        out << "LYRICLOG1\n";
        out << "not a number\tx\t0\t1\t0\t0\ta\tg\tt\n";
        out << "1700000000\tid1\t0\t1\t0\t-1\tArtist\t\tTitle\n";
        out << "short\tline\n";
    }
    ListeningLog log;
    ASSERT_TRUE(log.load(path));
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log.records()[0].id, "id1");
    std::remove(path.c_str());
}

TEST(ListeningLogTest, AMissingOrForeignFileLoadsNothing) {
    ListeningLog log;
    EXPECT_FALSE(log.load("/nonexistent/path/xyz.txt"));
    const auto path = (std::filesystem::temp_directory_path() / "lyric_listening_log_foreign.txt").string();
    { std::ofstream out(path); out << "hello\n"; }
    EXPECT_FALSE(log.load(path));
    std::remove(path.c_str());
}
