#include "Lyric/series/FilenameParser.hpp"
#include <gtest/gtest.h>

using lyric::series::normaliseShowKey;
using lyric::series::parseFilename;
using lyric::series::parseSeasonFolder;

TEST(FilenameParserTest, ParsesStandardSxxExx) {
    auto p = parseFilename("[Trix] Demon Slayer S01E01 [79E7978A].mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Demon Slayer");
    EXPECT_EQ(p->season, 1);
    EXPECT_EQ(p->episode, 1);
    EXPECT_FALSE(p->episodeEnd.has_value());
    EXPECT_FALSE(p->absoluteNumbering);
}

TEST(FilenameParserTest, ParsesLowercaseWithHyphenSeparators) {
    auto p = parseFilename("The-Boondocks-s3-e2_1080p.mp4");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "The Boondocks");
    EXPECT_EQ(p->season, 3);
    EXPECT_EQ(p->episode, 2);
}

TEST(FilenameParserTest, ParsesDottedScenePatternName) {
    auto p = parseFilename("Show.Name.S02E10.720p.WEB-DL.x264-GRP.mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Show Name");
    EXPECT_EQ(p->season, 2);
    EXPECT_EQ(p->episode, 10);
}

TEST(FilenameParserTest, ParsesSeasonXEpisode) {
    auto p = parseFilename("Some Show 1x05.avi");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Some Show");
    EXPECT_EQ(p->season, 1);
    EXPECT_EQ(p->episode, 5);
}

TEST(FilenameParserTest, ParsesSpelledOutSeasonEpisode) {
    auto p = parseFilename("Some Show Season 2 Episode 3.mp4");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Some Show");
    EXPECT_EQ(p->season, 2);
    EXPECT_EQ(p->episode, 3);
}

TEST(FilenameParserTest, ParsesFansubAbsoluteNumbering) {
    auto p = parseFilename("[Group]_Show_-_05_1080p.mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Show");
    EXPECT_FALSE(p->season.has_value());
    EXPECT_EQ(p->episode, 5);
    EXPECT_TRUE(p->absoluteNumbering);
}

TEST(FilenameParserTest, AbsoluteNumberingIgnoresVersionSuffix) {
    auto p = parseFilename("[Group] Show Name - 12v2 [1080p][ABCD1234].mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Show Name");
    EXPECT_EQ(p->episode, 12);
}

TEST(FilenameParserTest, ResolutionAfterDashIsNotAnEpisode) {
    EXPECT_FALSE(parseFilename("Some Movie - 1080p.mkv").has_value());
}

TEST(FilenameParserTest, ParsesMultiEpisodeFiles) {
    auto a = parseFilename("Show.S01E05E06.mkv");
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->episode, 5);
    EXPECT_EQ(a->episodeEnd, 6);

    auto b = parseFilename("Show.S01E05-E07.mkv");
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(b->episode, 5);
    EXPECT_EQ(b->episodeEnd, 7);
}

TEST(FilenameParserTest, ResolutionLikeNumbersAreNotSeasonXEpisode) {
    EXPECT_FALSE(parseFilename("Some.Clip.1920x1080.mkv").has_value());
}

TEST(FilenameParserTest, MovieWithoutEpisodeMarkerReturnsNullopt) {
    EXPECT_FALSE(parseFilename("Some.Movie.2019.1080p.BluRay.mkv").has_value());
}

TEST(FilenameParserTest, OnlyExaminesTheFileNameNotTheFolders) {
    auto p = parseFilename("Shows/Season 3/Show - 07.mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Show");
    EXPECT_EQ(p->episode, 7);
}

TEST(FilenameParserTest, BareEpisodeMarkerLeavesShowNameEmpty) {
    auto p = parseFilename("S01E02.mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(p->showName.empty());
    EXPECT_EQ(p->season, 1);
    EXPECT_EQ(p->episode, 2);
}

TEST(FilenameParserTest, KeepsHyphensInNamesThatAlreadyHaveSpaces) {
    auto p = parseFilename("Spider-Man Unlimited S01E03.mkv");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Spider-Man Unlimited");
}

TEST(FilenameParserTest, ParsesSeasonFolders) {
    EXPECT_EQ(parseSeasonFolder("Season 1"), 1);
    EXPECT_EQ(parseSeasonFolder("season 02"), 2);
    EXPECT_EQ(parseSeasonFolder("S3"), 3);
    EXPECT_EQ(parseSeasonFolder("Specials"), 0);
    EXPECT_FALSE(parseSeasonFolder("Demon Slayer").has_value());
    EXPECT_FALSE(parseSeasonFolder("Season One").has_value());
}

TEST(FilenameParserTest, ShowKeysIgnoreCaseAndPunctuation) {
    EXPECT_EQ(normaliseShowKey("The Boondocks"), normaliseShowKey("the.boondocks"));
    EXPECT_EQ(normaliseShowKey("The-Boondocks"), "theboondocks");
    EXPECT_NE(normaliseShowKey("Show A"), normaliseShowKey("Show B"));
}

// Names with letters outside plain ASCII (accents, other scripts) must not break parsing: on
// Windows a narrow-string conversion of such a path used to throw and end the program.
TEST(FilenameParserTest, ANonAsciiFolderAndFileNameParseWithoutThrowing) {
    const std::string path = "D:/Shows/Se\xC3\xB1or Dram\xC3\xA9/Season 1/Se\xC3\xB1or Dram\xC3\xA9 S01E02 \xC3\xB1" "and\xC3\xBA.mkv";
    std::optional<lyric::series::ParsedEpisode> p;
    ASSERT_NO_THROW(p = parseFilename(path));
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->showName, "Se\xC3\xB1or Dram\xC3\xA9");
    EXPECT_EQ(p->season, 1);
    EXPECT_EQ(p->episode, 2);
}
