#include "Lyric/core/LocalBrowse.hpp"

#include <gtest/gtest.h>

#include <set>

using lyric::core::folderLeafName;
using lyric::core::groupTracksByFolder;
using lyric::core::isUnderFolder;
using lyric::core::LibraryTrack;
using lyric::core::pickSuggestions;

namespace {

LibraryTrack track(const std::string& path, const std::string& artist = "A", int plays = 0, bool liked = false) {
    LibraryTrack t;
    t.path = path;
    t.title = path;
    t.artist = artist;
    t.playCount = plays;
    t.liked = liked;
    return t;
}

} // namespace

// ---- isUnderFolder / folderLeafName -----------------------------------------------

TEST(LocalBrowseTest, ASiblingWithTheSamePrefixIsNotInsideTheFolder) {
    EXPECT_TRUE(isUnderFolder("D:\\Music\\Rock\\a.mp3", "D:\\Music"));
    EXPECT_TRUE(isUnderFolder("D:/Music/Rock/a.mp3", "D:\\Music\\"));
    EXPECT_FALSE(isUnderFolder("D:\\Music2\\a.mp3", "D:\\Music"));
    EXPECT_FALSE(isUnderFolder("D:\\Mus", "D:\\Music"));
}

TEST(LocalBrowseTest, TheFolderItselfCountsAsUnderItself) {
    EXPECT_TRUE(isUnderFolder("D:\\Music", "D:\\Music"));
    EXPECT_TRUE(isUnderFolder("D:\\Music\\", "D:\\Music"));
}

TEST(LocalBrowseTest, WindowsPathsIgnoreTheCaseOfLettersAndTheKindOfSlash) {
    EXPECT_TRUE(isUnderFolder("d:/music/rock/a.mp3", "D:\\Music"));
}

TEST(LocalBrowseTest, ADriveRootContainsEverythingOnTheDrive) {
    EXPECT_TRUE(isUnderFolder("C:\\a.mp3", "C:\\"));
    EXPECT_TRUE(isUnderFolder("/home/a.mp3", "/"));
}

TEST(LocalBrowseTest, LeafNameIsTheLastComponent) {
    EXPECT_EQ(folderLeafName("D:\\Music\\Rock"), "Rock");
    EXPECT_EQ(folderLeafName("D:\\Music\\Rock\\"), "Rock");
    EXPECT_EQ(folderLeafName("/srv/media/Movies"), "Movies");
    EXPECT_EQ(folderLeafName("D:\\"), "D:");
}

// ---- groupTracksByFolder ------------------------------------------------------------

TEST(LocalBrowseTest, SongsAreGroupedByTheSubFolderDirectlyBelowTheRoot) {
    const std::vector<LibraryTrack> tracks = {
        track("D:\\Music\\Rock\\a.mp3"), track("D:\\Music\\Rock\\Live\\b.mp3"), track("D:\\Music\\Jazz\\c.mp3"),
        track("E:\\Other\\d.mp3"),
    };
    const auto groups = groupTracksByFolder("D:\\Music", tracks);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].name, "Jazz");  // sorted by name
    EXPECT_EQ(groups[0].trackCount, 1);
    EXPECT_EQ(groups[0].path, "D:\\Music\\Jazz");
    EXPECT_TRUE(groups[0].recursive);
    EXPECT_EQ(groups[1].name, "Rock");
    EXPECT_EQ(groups[1].trackCount, 2) << "a song in a nested folder belongs to the top sub-folder";
    EXPECT_EQ(groups[1].path, "D:\\Music\\Rock");
}

TEST(LocalBrowseTest, SongsDirectlyInTheRootFormAFirstGroupOfTheirOwn) {
    const std::vector<LibraryTrack> tracks = {track("D:\\Music\\x.mp3"), track("D:\\Music\\y.mp3"),
                                              track("D:\\Music\\Rock\\a.mp3")};
    const auto groups = groupTracksByFolder("D:\\Music\\", tracks);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].name, "Music");
    EXPECT_EQ(groups[0].trackCount, 2);
    EXPECT_FALSE(groups[0].recursive);
    EXPECT_EQ(groups[0].path, "D:\\Music");
    EXPECT_EQ(groups[1].name, "Rock");
}

TEST(LocalBrowseTest, FoldersWhoseNamesDifferOnlyInCaseAreOneGroup) {
    const std::vector<LibraryTrack> tracks = {track("/m/Rock/a.mp3"), track("/m/rock/b.mp3")};
    const auto groups = groupTracksByFolder("/m", tracks);
    ASSERT_EQ(groups.size(), 1u);
    EXPECT_EQ(groups[0].trackCount, 2);
}

TEST(LocalBrowseTest, NoSongsUnderTheRootGivesNoGroups) {
    EXPECT_TRUE(groupTracksByFolder("D:\\Music", {track("E:\\x.mp3")}).empty());
    EXPECT_TRUE(groupTracksByFolder("D:\\Music", {}).empty());
}

// ---- pickSuggestions ----------------------------------------------------------------

TEST(LocalBrowseTest, SuggestionsAreUnplayedSongsFromArtistsYouPlayTheMost) {
    std::vector<LibraryTrack> all = {
        track("fav-played", "Fav", 9),     track("fav-new1", "Fav", 0), track("fav-new2", "Fav", 0),
        track("other-new1", "Other", 0),   track("other-played", "Other", 1),
        track("stranger-new", "Stranger", 0),
    };
    const auto picks = pickSuggestions(all, 3, 1);
    ASSERT_EQ(picks.size(), 3u);
    EXPECT_EQ(picks[0].artist, "Fav");
    EXPECT_EQ(picks[1].artist, "Fav");
    for (const auto& p : picks) {
        EXPECT_EQ(p.playCount, 0) << p.path << " was already played";
    }
}

TEST(LocalBrowseTest, NoMoreThanTwoSongsPerArtistWhileThereAreOthersToChooseFrom) {
    std::vector<LibraryTrack> all;
    for (int i = 0; i < 6; ++i) all.push_back(track("a" + std::to_string(i), "Same", 0));
    all.push_back(track("b0", "Other", 0));
    all.push_back(track("c0", "Third", 0));
    const auto picks = pickSuggestions(all, 4, 7);
    ASSERT_EQ(picks.size(), 4u);
    int same = 0;
    for (const auto& p : picks) same += (p.artist == "Same");
    EXPECT_EQ(same, 2);
}

TEST(LocalBrowseTest, ASmallLibraryStillFillsTheListByRelaxingTheArtistCap) {
    std::vector<LibraryTrack> all;
    for (int i = 0; i < 5; ++i) all.push_back(track("a" + std::to_string(i), "Same", 0));
    EXPECT_EQ(pickSuggestions(all, 4, 3).size(), 4u);
}

TEST(LocalBrowseTest, TheSameSeedGivesTheSameSuggestionsAndAnotherSeedMayChangeThem) {
    std::vector<LibraryTrack> all;
    for (int i = 0; i < 40; ++i) all.push_back(track("t" + std::to_string(i), "Artist" + std::to_string(i), 0));
    const auto a = pickSuggestions(all, 8, 100);
    const auto b = pickSuggestions(all, 8, 100);
    const auto c = pickSuggestions(all, 8, 101);
    ASSERT_EQ(a.size(), 8u);
    for (size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i].path, b[i].path);
    std::set<std::string> sa, sc;
    for (const auto& t : a) sa.insert(t.path);
    for (const auto& t : c) sc.insert(t.path);
    EXPECT_NE(sa, sc) << "a new day should bring a different list";
}

TEST(LocalBrowseTest, WhenEverythingWasPlayedSuggestionsComeFromTheWholeLibrary) {
    std::vector<LibraryTrack> all = {track("a", "A", 3), track("b", "B", 1)};
    EXPECT_EQ(pickSuggestions(all, 5, 1).size(), 2u);
}

TEST(LocalBrowseTest, NothingToSuggestFromAnEmptyLibraryOrForZero) {
    EXPECT_TRUE(pickSuggestions({}, 5, 1).empty());
    EXPECT_TRUE(pickSuggestions({track("a")}, 0, 1).empty());
}
