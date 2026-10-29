#include "Lyric/series/SeriesCatalogue.hpp"
#include "Lyric/core/PathUtil.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using lyric::series::formatNumberRanges;
using lyric::series::SeriesCatalogue;

namespace {

// Looks up a season, failing the test (instead of crashing) if absent.
const lyric::series::Season* findSeason(const SeriesCatalogue& catalogue,
                                        const std::string& showKey, int season) {
    const auto showIt = catalogue.shows().find(showKey);
    if (showIt == catalogue.shows().end()) {
        return nullptr;
    }
    const auto seasonIt = showIt->second.seasons.find(season);
    return seasonIt == showIt->second.seasons.end() ? nullptr : &seasonIt->second;
}

} // namespace

TEST(SeriesCatalogueTest, DetectsTheHandoutsMissingEpisodeFour) {
    SeriesCatalogue catalogue;
    for (int e : {1, 2, 3, 5}) {
        catalogue.addFile("Show/Show.S01E0" + std::to_string(e) + ".mkv");
    }
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->missingEpisodes, std::vector<int>{4});
    EXPECT_TRUE(season->duplicateEpisodes.empty());
}

TEST(SeriesCatalogueTest, GroupsByShowThenSeasonAndSortsEpisodes) {
    SeriesCatalogue catalogue;
    catalogue.addFile("a/Alpha.S02E02.mkv");
    catalogue.addFile("a/Alpha.S01E03.mkv");
    catalogue.addFile("a/Alpha.S01E01.mkv");
    catalogue.addFile("b/Beta.S01E01.mkv");
    catalogue.addFile("a/Alpha.S01E02.mkv");

    ASSERT_EQ(catalogue.shows().size(), 2u);
    const auto* season1 = findSeason(catalogue, "alpha", 1);
    ASSERT_NE(season1, nullptr);
    ASSERT_EQ(season1->episodes.size(), 3u);
    EXPECT_EQ(season1->episodes[0].number, 1);
    EXPECT_EQ(season1->episodes[1].number, 2);
    EXPECT_EQ(season1->episodes[2].number, 3);
    EXPECT_TRUE(season1->missingEpisodes.empty());
    EXPECT_NE(findSeason(catalogue, "alpha", 2), nullptr);
}

TEST(SeriesCatalogueTest, DifferentSpellingsOfOneShowShareAnEntry) {
    SeriesCatalogue catalogue;
    catalogue.addFile("x/The-Boondocks-s3-e1_1080p.mp4");
    catalogue.addFile("x/The.Boondocks.S03E02.mkv");
    catalogue.addFile("x/the boondocks S03E03.mkv");
    EXPECT_EQ(catalogue.shows().size(), 1u);
    EXPECT_EQ(catalogue.shows().begin()->second.name, "The Boondocks");
}

TEST(SeriesCatalogueTest, FlagsMissingLeadingEpisodesByDefault) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Show.S01E03.mkv");
    catalogue.addFile("Show.S01E04.mkv");
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->missingEpisodes, (std::vector<int>{1, 2}));
}

TEST(SeriesCatalogueTest, LeadingEpisodeCheckCanBeDisabled) {
    SeriesCatalogue catalogue(SeriesCatalogue::Options{.flagMissingLeadingEpisodes = false});
    catalogue.addFile("Show.S01E03.mkv");
    catalogue.addFile("Show.S01E05.mkv");
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->missingEpisodes, std::vector<int>{4});
}

TEST(SeriesCatalogueTest, ReportsDuplicateEpisodes) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Show.S01E01.720p.mkv");
    catalogue.addFile("Show.S01E01.1080p.mkv");
    catalogue.addFile("Show.S01E02.mkv");
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->duplicateEpisodes, std::vector<int>{1});
    EXPECT_TRUE(season->missingEpisodes.empty());
}

TEST(SeriesCatalogueTest, MultiEpisodeFilesCoverTheirWholeRange) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Show.S01E01E02.mkv");
    catalogue.addFile("Show.S01E03.mkv");
    catalogue.addFile("Show.S01E05.mkv");
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->missingEpisodes, std::vector<int>{4});
    EXPECT_TRUE(season->duplicateEpisodes.empty());
}

TEST(SeriesCatalogueTest, TakesSeasonFromFolderWhenFilenameLacksIt) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Library/Some Show/Season 2/Some Show - 03.mkv");
    const auto* season = findSeason(catalogue, "someshow", 2);
    ASSERT_NE(season, nullptr);
    EXPECT_FALSE(season->numberInferred);
    EXPECT_EQ(season->episodes[0].number, 3);
}

TEST(SeriesCatalogueTest, AssumesSeasonOneAndSaysSoWhenNothingStatesIt) {
    SeriesCatalogue catalogue;
    catalogue.addFile("[Group]_Show_-_05_1080p.mkv");
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_TRUE(season->numberInferred);
}

TEST(SeriesCatalogueTest, UsesFolderNamesWhenFilenameHasNoTitle) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Library/Foo Bar/Season 1/S01E02.mkv");
    catalogue.addFile("Library/Baz/S01E01.mkv");
    EXPECT_NE(findSeason(catalogue, "foobar", 1), nullptr);
    EXPECT_NE(findSeason(catalogue, "baz", 1), nullptr);
}

TEST(SeriesCatalogueTest, AbsoluteNumberedSeasonsDoNotReportEpisodesBeforeTheirStart) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Show/Season 2/Show - 13.mkv");
    catalogue.addFile("Show/Season 2/Show - 14.mkv");
    catalogue.addFile("Show/Season 2/Show - 16.mkv");
    const auto* season = findSeason(catalogue, "show", 2);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->missingEpisodes, std::vector<int>{15});
}

TEST(SeriesCatalogueTest, SpecialsSeasonMayStartAboveOne) {
    SeriesCatalogue catalogue;
    catalogue.addFile("Show/Specials/Show S00E03.mkv");
    catalogue.addFile("Show/Specials/Show S00E04.mkv");
    const auto* season = findSeason(catalogue, "show", 0);
    ASSERT_NE(season, nullptr);
    EXPECT_TRUE(season->missingEpisodes.empty());
}

TEST(SeriesCatalogueTest, RemembersFilesItCouldNotParse) {
    SeriesCatalogue catalogue;
    EXPECT_FALSE(catalogue.addFile("Movies/Some.Movie.2019.mkv"));
    EXPECT_TRUE(catalogue.shows().empty());
    ASSERT_EQ(catalogue.unparsedFiles().size(), 1u);
    EXPECT_EQ(catalogue.unparsedFiles()[0], "Movies/Some.Movie.2019.mkv");
}

TEST(SeriesCatalogueTest, ScanDirectoryFindsVideosRecursivelyAndIgnoresOtherFiles) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "lyric_series_scan_test";
    fs::remove_all(root);
    fs::create_directories(root / "Show" / "Season 1");

    auto touch = [](const fs::path& p) { std::ofstream(p).put('x'); };
    touch(root / "Show" / "Season 1" / "Show.S01E01.mkv");
    touch(root / "Show" / "Season 1" / "Show.S01E02.MP4");  // extension case ignored
    touch(root / "Show" / "Season 1" / "Show.S01E03.srt");  // not a video
    touch(root / "Show" / "notes.txt");

    SeriesCatalogue catalogue;
    EXPECT_EQ(catalogue.scanDirectory(root), 2u);
    const auto* season = findSeason(catalogue, "show", 1);
    ASSERT_NE(season, nullptr);
    EXPECT_EQ(season->episodes.size(), 2u);

    SeriesCatalogue empty;
    EXPECT_EQ(empty.scanDirectory(root / "does_not_exist"), 0u);

    fs::remove_all(root);
}

TEST(SeriesCatalogueTest, FormatsNumberRanges) {
    EXPECT_EQ(formatNumberRanges({}), "");
    EXPECT_EQ(formatNumberRanges({4}), "4");
    EXPECT_EQ(formatNumberRanges({1, 2, 3, 7, 9, 10}), "1-3, 7, 9-10");
}

// Folders and files with accented letters are read from disk and filed without throwing (on
// Windows, converting such a path to a narrow string used to throw and end the program).
TEST(SeriesCatalogueTest, ScansAFolderWhoseNamesHaveAccentedLetters) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / lyric::core::pathFromUtf8("lyric_catalogue_t\xC3\xA9st");
    fs::remove_all(root);
    const fs::path season = root / lyric::core::pathFromUtf8("Se\xC3\xB1or Dram\xC3\xA9") / "Season 1";
    fs::create_directories(season);
    for (const char* name : {"Se\xC3\xB1or Dram\xC3\xA9 S01E01.mkv", "Se\xC3\xB1or Dram\xC3\xA9 S01E02.mkv"}) {
        std::ofstream(season / lyric::core::pathFromUtf8(name)) << "x";
    }
    SeriesCatalogue catalogue;
    std::size_t added = 0;
    ASSERT_NO_THROW(added = catalogue.scanDirectory(root));
    EXPECT_EQ(added, 2u);
    ASSERT_EQ(catalogue.shows().size(), 1u);
    EXPECT_EQ(catalogue.shows().begin()->second.name, "Se\xC3\xB1or Dram\xC3\xA9");
    fs::remove_all(root);
}
