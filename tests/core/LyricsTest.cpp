#include "Lyric/core/Lyrics.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

using lyric::core::currentLyricIndex;
using lyric::core::loadLyricsForTrack;
using lyric::core::Lyrics;
using lyric::core::parseLyrics;

namespace fs = std::filesystem;

TEST(LyricsTest, ParsesBasicTimestampedLines) {
    const auto lyrics = parseLyrics("[00:12.00]First line\n[00:15.50]Second line\n[01:02.25]Third line\n");
    ASSERT_TRUE(lyrics);
    EXPECT_TRUE(lyrics->synced);
    ASSERT_EQ(lyrics->lines.size(), 3u);
    EXPECT_DOUBLE_EQ(lyrics->lines[0].timeSeconds, 12.0);
    EXPECT_EQ(lyrics->lines[0].text, "First line");
    EXPECT_DOUBLE_EQ(lyrics->lines[1].timeSeconds, 15.5);
    EXPECT_DOUBLE_EQ(lyrics->lines[2].timeSeconds, 62.25);
}

TEST(LyricsTest, AcceptsTheCommonTimestampVariants) {
    const auto lyrics = parseLyrics("[1:05]no fraction\n[01:06.123]millis\n[01:07:50]colon fraction\n[01:08.5]tenths\n");
    ASSERT_TRUE(lyrics);
    ASSERT_EQ(lyrics->lines.size(), 4u);
    EXPECT_DOUBLE_EQ(lyrics->lines[0].timeSeconds, 65.0);
    EXPECT_NEAR(lyrics->lines[1].timeSeconds, 66.123, 1e-9);
    EXPECT_NEAR(lyrics->lines[2].timeSeconds, 67.5, 1e-9);
    EXPECT_NEAR(lyrics->lines[3].timeSeconds, 68.5, 1e-9);
}

TEST(LyricsTest, SeveralTimestampsOnOneLineRepeatTheText) {
    const auto lyrics = parseLyrics("[00:10.00][00:40.00]Chorus line\n[00:20.00]Verse\n");
    ASSERT_TRUE(lyrics);
    ASSERT_EQ(lyrics->lines.size(), 3u);
    EXPECT_EQ(lyrics->lines[0].text, "Chorus line");
    EXPECT_EQ(lyrics->lines[1].text, "Verse");
    EXPECT_EQ(lyrics->lines[2].text, "Chorus line");
    EXPECT_DOUBLE_EQ(lyrics->lines[2].timeSeconds, 40.0);
}

TEST(LyricsTest, LinesAreSortedByTimeEvenIfTheFileIsNot) {
    const auto lyrics = parseLyrics("[00:30.00]late\n[00:05.00]early\n[00:10.00]middle\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "early");
    EXPECT_EQ(lyrics->lines[1].text, "middle");
    EXPECT_EQ(lyrics->lines[2].text, "late");
}

TEST(LyricsTest, MetadataTagsAreIgnored) {
    const auto lyrics = parseLyrics("[ti:Song]\n[ar:Artist]\n[al:Album]\n[by:someone]\n[00:01.00]Hello\n");
    ASSERT_TRUE(lyrics);
    ASSERT_EQ(lyrics->lines.size(), 1u);
    EXPECT_EQ(lyrics->lines[0].text, "Hello");
}

TEST(LyricsTest, PositiveOffsetMakesLyricsAppearEarlier) {
    const auto lyrics = parseLyrics("[offset:+500]\n[00:10.00]Line\n");
    ASSERT_TRUE(lyrics);
    EXPECT_DOUBLE_EQ(lyrics->lines[0].timeSeconds, 9.5);

    const auto later = parseLyrics("[offset:-250]\n[00:10.00]Line\n");
    ASSERT_TRUE(later);
    EXPECT_DOUBLE_EQ(later->lines[0].timeSeconds, 10.25);
}

TEST(LyricsTest, OffsetNeverPushesATimeBelowZero) {
    const auto lyrics = parseLyrics("[offset:2000]\n[00:01.00]Line\n");
    ASSERT_TRUE(lyrics);
    EXPECT_DOUBLE_EQ(lyrics->lines[0].timeSeconds, 0.0);
}

TEST(LyricsTest, EnhancedWordTimestampsAreStrippedFromTheText) {
    const auto lyrics = parseLyrics("[00:12.00]<00:12.00>In <00:12.40>every <00:12.90>beat\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "In every beat");
}

TEST(LyricsTest, EmptyTimestampedLinesAreKeptAsInstrumentalGaps) {
    const auto lyrics = parseLyrics("[00:10.00]Sing\n[00:20.00]\n[00:30.00]Again\n");
    ASSERT_TRUE(lyrics);
    ASSERT_EQ(lyrics->lines.size(), 3u);
    EXPECT_EQ(lyrics->lines[1].text, "");
}

TEST(LyricsTest, HandlesWindowsLineEndingsAndAByteOrderMark) {
    const auto lyrics = parseLyrics("\xEF\xBB\xBF[00:01.00]One\r\n[00:02.00]Two\r\n");
    ASSERT_TRUE(lyrics);
    ASSERT_EQ(lyrics->lines.size(), 2u);
    EXPECT_EQ(lyrics->lines[0].text, "One");
    EXPECT_EQ(lyrics->lines[1].text, "Two");
}

TEST(LyricsTest, KeepsUtf8TextIntact) {
    const auto lyrics = parseLyrics("[00:01.00]Café del Mar – 夜に駆ける\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "Café del Mar – 夜に駆ける");
}

TEST(LyricsTest, TextWithoutTimestampsBecomesUnsyncedLyrics) {
    const auto lyrics = parseLyrics("\nFirst line\nSecond line\n\nNew stanza\n\n");
    ASSERT_TRUE(lyrics);
    EXPECT_FALSE(lyrics->synced);
    ASSERT_EQ(lyrics->lines.size(), 4u);  // outer blank lines trimmed, the stanza break kept
    EXPECT_EQ(lyrics->lines[0].text, "First line");
    EXPECT_EQ(lyrics->lines[2].text, "");
    EXPECT_EQ(lyrics->lines[3].text, "New stanza");
    EXPECT_DOUBLE_EQ(lyrics->lines[0].timeSeconds, -1.0);
}

TEST(LyricsTest, EmptyOrWhitespaceInputIsNotLyrics) {
    EXPECT_FALSE(parseLyrics(""));
    EXPECT_FALSE(parseLyrics("  \n\r\n  "));
    EXPECT_FALSE(parseLyrics("[ti:Only metadata]\n"));
}

TEST(LyricsTest, SectionMarkersInPlainLyricsAreKept) {
    const auto lyrics = parseLyrics("[Verse 1]\nFirst words\n[Chorus]\nSing along\n");
    ASSERT_TRUE(lyrics);
    EXPECT_FALSE(lyrics->synced);
    ASSERT_EQ(lyrics->lines.size(), 4u);
    EXPECT_EQ(lyrics->lines[0].text, "[Verse 1]");
}

TEST(LyricsTest, CurrentLineFollowsPlaybackPosition) {
    const auto lyrics = parseLyrics("[00:10.00]A\n[00:20.00]B\n[00:30.00]C\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(currentLyricIndex(*lyrics, 0.0), -1);
    EXPECT_EQ(currentLyricIndex(*lyrics, 9.99), -1);
    EXPECT_EQ(currentLyricIndex(*lyrics, 10.0), 0);   // a line is current AT its timestamp
    EXPECT_EQ(currentLyricIndex(*lyrics, 19.99), 0);
    EXPECT_EQ(currentLyricIndex(*lyrics, 20.0), 1);
    EXPECT_EQ(currentLyricIndex(*lyrics, 31.0), 2);
    EXPECT_EQ(currentLyricIndex(*lyrics, 9999.0), 2);
}

TEST(LyricsTest, CurrentLineIsAlwaysMinusOneForUnsyncedLyrics) {
    const auto lyrics = parseLyrics("just words\nmore words\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(currentLyricIndex(*lyrics, 5.0), -1);
    EXPECT_EQ(currentLyricIndex(Lyrics{}, 5.0), -1);
}

TEST(LyricsTest, SidecarLrcFileBesideTheAudioWins) {
    const fs::path dir = fs::temp_directory_path() / "lyric_lyrics_sidecar";
    fs::create_directories(dir);
    {
        std::ofstream(dir / "song.lrc", std::ios::binary) << "[00:03.00]From the sidecar\n";
    }
    const auto lyrics = loadLyricsForTrack((dir / "song.mp3").string(), "[00:01.00]From the tag\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "From the sidecar");
    fs::remove_all(dir);
}

TEST(LyricsTest, FallsBackToEmbeddedLyricsWhenThereIsNoSidecar) {
    const fs::path dir = fs::temp_directory_path() / "lyric_lyrics_embedded";
    fs::create_directories(dir);
    const auto lyrics = loadLyricsForTrack((dir / "song.mp3").string(), "[00:01.00]From the tag\n");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "From the tag");
    EXPECT_FALSE(loadLyricsForTrack((dir / "song.mp3").string()));
    fs::remove_all(dir);
}

TEST(LyricsTest, AnUnusableSidecarFallsThroughToTheEmbeddedLyrics) {
    const fs::path dir = fs::temp_directory_path() / "lyric_lyrics_badsidecar";
    fs::create_directories(dir);
    {
        std::ofstream(dir / "song.lrc", std::ios::binary) << "   \n";
    }
    const auto lyrics = loadLyricsForTrack((dir / "song.mp3").string(), "plain tag text");
    ASSERT_TRUE(lyrics);
    EXPECT_EQ(lyrics->lines[0].text, "plain tag text");
    fs::remove_all(dir);
}
