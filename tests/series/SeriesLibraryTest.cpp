// The Series screen's data: grouping, gaps, quality anomalies, next-episode logic.

#include "Lyric/series/SeriesLibrary.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>

using namespace lyric::series;

namespace {

MediaInfo hd(int height = 1080, double fps = 24.0, int channels = 2) {
    MediaInfo i;
    i.hasVideo = true;
    i.width = height * 16 / 9;
    i.height = height;
    i.frameRate = fps;
    i.hasAudio = true;
    i.audioCodec = "aac";
    i.audioChannels = channels;
    i.durationSeconds = 1400;
    return i;
}

SeriesLibrary fakeLibrary(std::map<std::string, MediaInfo> byFile = {}) {
    return SeriesLibrary([byFile](const std::string& path) -> std::optional<MediaInfo> {
        const auto it = byFile.find(path);
        return it == byFile.end() ? hd() : it->second;
    });
}

std::vector<std::string> season(const std::string& show, int s, std::initializer_list<int> episodes) {
    std::vector<std::string> files;
    for (int e : episodes) {
        char name[160];
        std::snprintf(name, sizeof(name), "/tv/%s/Season %d/%s.S%02dE%02d.mkv", show.c_str(), s, show.c_str(), s, e);
        files.push_back(name);
    }
    return files;
}

} // namespace

TEST(SeriesLibraryTest, GroupsFilesIntoShowsSeasonsAndEpisodes) {
    auto files = season("Alpha", 1, {1, 2, 3});
    const auto beta = season("Beta", 2, {1, 2});
    files.insert(files.end(), beta.begin(), beta.end());
    const auto snap = fakeLibrary().build(files);
    ASSERT_EQ(snap.shows.size(), 2u);
    EXPECT_EQ(snap.shows[0].name, "Alpha");
    EXPECT_EQ(snap.shows[0].episodeCount, 3);
    ASSERT_EQ(snap.shows[1].seasons.size(), 1u);
    EXPECT_EQ(snap.shows[1].seasons[0].number, 2);
    EXPECT_EQ(snap.fileCount, 5u);
}

TEST(SeriesLibraryTest, FlagsMissingEpisodesAndFormatsThem) {
    const auto snap = fakeLibrary().build(season("Alpha", 1, {1, 2, 3, 5, 8, 9}));
    const auto& s = snap.shows.at(0).seasons.at(0);
    EXPECT_EQ(s.missingEpisodes, (std::vector<int>{4, 6, 7}));
    EXPECT_EQ(s.missingText, "4, 6-7");
    EXPECT_EQ(snap.shows[0].missingCount, 3);
}

TEST(SeriesLibraryTest, ASeasonWithNoGapsHasNoMissingText) {
    const auto snap = fakeLibrary().build(season("Alpha", 1, {1, 2, 3}));
    EXPECT_TRUE(snap.shows[0].seasons[0].missingText.empty());
}

TEST(SeriesLibraryTest, EpisodesAreSortedWhateverTheInputOrder) {
    auto files = season("Alpha", 1, {3, 1, 2});
    const auto snap = fakeLibrary().build(files);
    const auto& eps = snap.shows[0].seasons[0].episodes;
    ASSERT_EQ(eps.size(), 3u);
    EXPECT_EQ(eps[0].number, 1);
    EXPECT_EQ(eps[2].number, 3);
}

TEST(SeriesLibraryTest, FlagsAnEpisodeOf720pInA1080pSeason) {
    const auto files = season("Alpha", 1, {1, 2, 3, 4});
    const auto snap = fakeLibrary({{files[2], hd(720)}}).build(files);
    const auto& s = snap.shows[0].seasons[0];
    EXPECT_EQ(s.anomalyCount, 1);
    ASSERT_EQ(s.episodes[2].anomalies.size(), 1u);
    EXPECT_EQ(s.episodes[2].anomalies[0].kind, AnomalyKind::Resolution);
    EXPECT_TRUE(s.episodes[0].anomalies.empty());
    EXPECT_EQ(snap.shows[0].anomalyCount, 1);
}

TEST(SeriesLibraryTest, FlagsADifferentFrameRateAndAudioLayout) {
    const auto files = season("Alpha", 1, {1, 2, 3, 4, 5});
    const auto snap = fakeLibrary({{files[1], hd(1080, 30.0)}, {files[3], hd(1080, 24.0, 6)}}).build(files);
    const auto& eps = snap.shows[0].seasons[0].episodes;
    EXPECT_FALSE(eps[1].anomalies.empty());
    EXPECT_FALSE(eps[3].anomalies.empty());
}

TEST(SeriesLibraryTest, AnEpisodeThatDiffersInSeveralWaysCountsOnce) {
    const auto files = season("Alpha", 1, {1, 2, 3, 4, 5});
    MediaInfo odd = hd(720, 30.0, 6);
    const auto snap = fakeLibrary({{files[2], odd}}).build(files);
    const auto& s = snap.shows[0].seasons[0];
    EXPECT_GE(s.episodes[2].anomalies.size(), 2u);
    EXPECT_EQ(s.anomalyCount, 1);
    EXPECT_EQ(snap.shows[0].anomalyCount, 1);
}

TEST(SeriesLibraryTest, UnreadableFilesHaveNoInfoAndNoAnomalies) {
    const auto files = season("Alpha", 1, {1, 2, 3});
    SeriesLibrary lib([](const std::string&) { return std::optional<MediaInfo>(); });
    const auto snap = lib.build(files);
    for (const auto& e : snap.shows[0].seasons[0].episodes) {
        EXPECT_FALSE(e.info.has_value());
        EXPECT_TRUE(e.anomalies.empty());
    }
}

TEST(SeriesLibraryTest, FilesWithUnreadableNamesAreListedSeparately) {
    auto files = season("Alpha", 1, {1, 2});
    files.push_back("/tv/random home movie.mp4");
    const auto snap = fakeLibrary().build(files);
    EXPECT_EQ(snap.unparsed.size(), 1u);
    EXPECT_EQ(snap.shows.size(), 1u);
}

TEST(SeriesLibraryTest, ProgressReportsEveryProbedFile) {
    const auto files = season("Alpha", 1, {1, 2, 3, 4});
    std::vector<std::pair<std::size_t, std::size_t>> seen;
    fakeLibrary().build(files, nullptr, [&](std::size_t d, std::size_t t) { seen.push_back({d, t}); });
    ASSERT_EQ(seen.size(), 4u);
    EXPECT_EQ(seen.back(), (std::pair<std::size_t, std::size_t>{4, 4}));
}

TEST(SeriesLibraryTest, CancellingStopsProbing) {
    const auto files = season("Alpha", 1, {1, 2, 3, 4, 5, 6});
    std::atomic<bool> cancel{false};
    int probed = 0;
    SeriesLibrary lib([&](const std::string&) {
        if (++probed == 2) {
            cancel = true;
        }
        return std::optional<MediaInfo>(hd());
    });
    const auto snap = lib.build(files, &cancel);
    EXPECT_EQ(probed, 2);
    EXPECT_EQ(snap.shows[0].episodeCount, 6) << "the files are still listed, just not probed";
}

TEST(SeriesLibraryTest, NextEpisodeWithinASeason) {
    const auto files = season("Alpha", 1, {1, 2, 3});
    const auto snap = fakeLibrary().build(files);
    EXPECT_EQ(nextEpisodePath(snap, files[0]), files[1]);
    EXPECT_EQ(nextEpisodePath(snap, files[1]), files[2]);
}

TEST(SeriesLibraryTest, NextEpisodeSkipsAGapAndCrossesIntoTheNextSeason) {
    auto files = season("Alpha", 1, {1, 3});
    const auto s2 = season("Alpha", 2, {1, 2});
    files.insert(files.end(), s2.begin(), s2.end());
    const auto snap = fakeLibrary().build(files);
    EXPECT_EQ(nextEpisodePath(snap, files[0]), files[1]) << "E02 is missing: go to E03";
    EXPECT_EQ(nextEpisodePath(snap, files[1]), files[2]) << "end of season 1 -> first of season 2";
    EXPECT_TRUE(nextEpisodePath(snap, files[3]).empty()) << "last episode of the show";
}

TEST(SeriesLibraryTest, NextEpisodeOfAnUnknownFileIsEmpty) {
    const auto snap = fakeLibrary().build(season("Alpha", 1, {1, 2}));
    EXPECT_TRUE(nextEpisodePath(snap, "/other/file.mkv").empty());
}

TEST(SeriesLibraryTest, FirstEpisodeOfAShow) {
    const auto files = season("Alpha", 1, {2, 3, 1});
    const auto snap = fakeLibrary().build(files);
    EXPECT_EQ(firstEpisodePath(snap, "Alpha"), files[2]);
    EXPECT_TRUE(firstEpisodePath(snap, "Nope").empty());
}

TEST(SeriesLibraryTest, QualityBadgesAreShortAndReadable) {
    EXPECT_EQ(qualityBadges(hd(1080, 24.0, 2)), (std::vector<std::string>{"1080p", "24 fps", "stereo"}));
    EXPECT_EQ(qualityBadges(hd(2160, 23.976, 6)), (std::vector<std::string>{"4K", "23.98 fps", "5.1"}));
    EXPECT_TRUE(qualityBadges(MediaInfo{}).empty());
}

TEST(SeriesLibraryTest, ScanningFoldersFindsVideoFilesOnceEvenIfFoldersOverlap) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "lyric_series_scan";
    fs::remove_all(root);
    fs::create_directories(root / "Alpha" / "Season 1");
    for (int e = 1; e <= 3; ++e) {
        std::ofstream(root / "Alpha" / "Season 1" / ("Alpha.S01E0" + std::to_string(e) + ".mkv")) << "x";
    }
    std::ofstream(root / "Alpha" / "Season 1" / "Alpha.S01E01.srt") << "sub";
    std::ofstream(root / "notes.txt") << "n";
    const auto snap = fakeLibrary().scan({root, root / "Alpha"});
    ASSERT_EQ(snap.shows.size(), 1u);
    EXPECT_EQ(snap.shows[0].episodeCount, 3) << "the .srt and .txt are not videos; overlapping folders count once";
    EXPECT_EQ(snap.fileCount, 3u);
    EXPECT_TRUE(isSeriesVideoFile("a/b.MKV"));
    EXPECT_FALSE(isSeriesVideoFile("a/b.srt"));
}

TEST(SeriesLibraryTest, AMissingFolderIsIgnored) {
    const auto snap = fakeLibrary().scan({std::filesystem::path("/definitely/not/here")});
    EXPECT_TRUE(snap.shows.empty());
    EXPECT_EQ(snap.fileCount, 0u);
}
