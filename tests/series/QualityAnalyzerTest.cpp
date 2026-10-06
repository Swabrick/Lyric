#include "Lyric/series/QualityAnalyzer.hpp"
#include <gtest/gtest.h>

using lyric::series::Anomaly;
using lyric::series::AnomalyKind;
using lyric::series::describeAnomaly;
using lyric::series::EpisodeMedia;
using lyric::series::findQualityAnomalies;

namespace {

EpisodeMedia makeEpisode(int number, int width, int height, double fps,
                         const std::string& audioCodec = "aac", int channels = 2) {
    EpisodeMedia episode;
    episode.episodeNumber = number;
    episode.path = "Show/Show.S01E" + std::to_string(number) + ".mkv";
    episode.info.hasVideo = true;
    episode.info.videoCodec = "h264";
    episode.info.width = width;
    episode.info.height = height;
    episode.info.frameRate = fps;
    episode.info.hasAudio = true;
    episode.info.audioCodec = audioCodec;
    episode.info.audioChannels = channels;
    return episode;
}

} // namespace

TEST(QualityAnalyzerTest, FlagsA720pEpisodeInA1080pSeason) {
    std::vector<EpisodeMedia> season;
    for (int e = 1; e <= 5; ++e) {
        season.push_back(makeEpisode(e, e == 3 ? 1280 : 1920, e == 3 ? 720 : 1080, 23.976));
    }
    const auto anomalies = findQualityAnomalies(season);
    ASSERT_EQ(anomalies.size(), 1u);
    EXPECT_EQ(anomalies[0].kind, AnomalyKind::Resolution);
    EXPECT_EQ(anomalies[0].episodeNumber, 3);
    EXPECT_EQ(anomalies[0].expected, "1920x1080");
    EXPECT_EQ(anomalies[0].actual, "1280x720");
    EXPECT_EQ(describeAnomaly(anomalies[0]),
              "E03 resolution: expected 1920x1080, found 1280x720");
}

TEST(QualityAnalyzerTest, ConsistentSeasonHasNoAnomalies) {
    std::vector<EpisodeMedia> season;
    for (int e = 1; e <= 6; ++e) {
        season.push_back(makeEpisode(e, 1920, 1080, 24.0));
    }
    EXPECT_TRUE(findQualityAnomalies(season).empty());
}

TEST(QualityAnalyzerTest, FlagsDifferentFrameRateButNotNtscVersusFilm) {
    std::vector<EpisodeMedia> season = {
        makeEpisode(1, 1920, 1080, 23.976), makeEpisode(2, 1920, 1080, 24.0),
        makeEpisode(3, 1920, 1080, 23.976), makeEpisode(4, 1920, 1080, 25.0)};
    const auto anomalies = findQualityAnomalies(season);
    ASSERT_EQ(anomalies.size(), 1u);
    EXPECT_EQ(anomalies[0].kind, AnomalyKind::FrameRate);
    EXPECT_EQ(anomalies[0].episodeNumber, 4);
    EXPECT_EQ(anomalies[0].expected, "23.976 fps");
    EXPECT_EQ(anomalies[0].actual, "25 fps");
}

TEST(QualityAnalyzerTest, FlagsAudioCodecAndChannelDifferences) {
    std::vector<EpisodeMedia> season = {
        makeEpisode(1, 1920, 1080, 24.0, "aac", 2), makeEpisode(2, 1920, 1080, 24.0, "aac", 2),
        makeEpisode(3, 1920, 1080, 24.0, "eac3", 6), makeEpisode(4, 1920, 1080, 24.0, "aac", 2)};
    const auto anomalies = findQualityAnomalies(season);
    ASSERT_EQ(anomalies.size(), 2u);
    EXPECT_EQ(anomalies[0].episodeNumber, 3);
    EXPECT_EQ(anomalies[0].kind, AnomalyKind::AudioCodec);
    EXPECT_EQ(anomalies[0].expected, "aac");
    EXPECT_EQ(anomalies[0].actual, "eac3");
    EXPECT_EQ(anomalies[1].episodeNumber, 3);
    EXPECT_EQ(anomalies[1].kind, AnomalyKind::AudioChannels);
    EXPECT_EQ(anomalies[1].actual, "6 channels");
}

TEST(QualityAnalyzerTest, LetterboxedVideoWithSameWidthIsNotFlagged) {
    std::vector<EpisodeMedia> season = {
        makeEpisode(1, 1920, 1080, 24.0), makeEpisode(2, 1920, 1080, 24.0),
        makeEpisode(3, 1920, 800, 24.0),  makeEpisode(4, 1920, 1080, 24.0)};
    EXPECT_TRUE(findQualityAnomalies(season).empty());
}

TEST(QualityAnalyzerTest, TooFewEpisodesMeansNoFlags) {
    std::vector<EpisodeMedia> season = {makeEpisode(1, 1920, 1080, 24.0),
                                        makeEpisode(2, 1280, 720, 24.0)};
    EXPECT_TRUE(findQualityAnomalies(season).empty());
}

TEST(QualityAnalyzerTest, EvenSplitHasNoTrustworthyBaselineSoNoFlags) {
    std::vector<EpisodeMedia> season = {
        makeEpisode(1, 1920, 1080, 24.0), makeEpisode(2, 1920, 1080, 24.0),
        makeEpisode(3, 1280, 720, 24.0),  makeEpisode(4, 1280, 720, 24.0)};
    EXPECT_TRUE(findQualityAnomalies(season).empty());
}

TEST(QualityAnalyzerTest, EpisodesWithoutAudioAreSkippedForAudioChecks) {
    std::vector<EpisodeMedia> season;
    for (int e = 1; e <= 4; ++e) {
        season.push_back(makeEpisode(e, 1920, 1080, 24.0));
    }
    season[1].info.hasAudio = false;
    season[1].info.audioCodec.clear();
    season[1].info.audioChannels = 0;
    EXPECT_TRUE(findQualityAnomalies(season).empty());
}

TEST(QualityAnalyzerTest, ResultIsSortedAndIndependentOfInputOrder) {
    std::vector<EpisodeMedia> season = {
        makeEpisode(5, 1280, 720, 24.0),  makeEpisode(1, 1920, 1080, 24.0),
        makeEpisode(2, 1920, 1080, 24.0), makeEpisode(3, 1280, 720, 24.0),
        makeEpisode(4, 1920, 1080, 24.0)};
    const auto anomalies = findQualityAnomalies(season);
    ASSERT_EQ(anomalies.size(), 2u);
    EXPECT_EQ(anomalies[0].episodeNumber, 3);
    EXPECT_EQ(anomalies[1].episodeNumber, 5);
}
