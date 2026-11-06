#include "Lyric/core/SimilarityRanker.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

using namespace lyric::core;

namespace {
TrackFeatures song(const std::string& id, const std::string& artist, const std::string& genre, double bpm = 0, double energy = -1, int key = -1, bool minor = false, int year = 0) {
    TrackFeatures t;
    t.id = id; t.title = id; t.artist = artist; t.genre = genre; t.bpm = bpm; t.energy = energy; t.keyIndex = key; t.minor = minor; t.year = year;
    return t;
}
}  // namespace

TEST(SimilarityRankerTest, SameArtistGenreAndFeelScoreHighest) {
    const auto seed = song("seed", "A", "Pop", 120, 0.8, 0, false, 2020);
    EXPECT_GT(similarityScore(seed, song("x", "A", "Pop", 121, 0.78, 0, false, 2021)), similarityScore(seed, song("y", "B", "Pop", 121, 0.78, 0, false, 2021)));
    EXPECT_GT(similarityScore(seed, song("y", "B", "Pop")), similarityScore(seed, song("z", "C", "Jazz")));
    EXPECT_NEAR(similarityScore(seed, song("q", "Q", "Jazz", 60, 0.1, 6, true, 1950)), 1.5, 1e-9) << "only the half-time tempo matches";
}

TEST(SimilarityRankerTest, HalfAndDoubleTimeCountAsTheSameTempo) {
    const auto a = song("a", "", "", 120);
    EXPECT_NEAR(similarityScore(a, song("b", "", "", 60)), 1.5, 1e-9);
    EXPECT_NEAR(similarityScore(a, song("b", "", "", 240)), 1.5, 1e-9);
    EXPECT_NEAR(similarityScore(a, song("b", "", "", 130)), 0.8, 1e-9) << "close, but not the same groove";
    EXPECT_NEAR(similarityScore(a, song("b", "", "", 150)), 0.0, 1e-9);
}

TEST(SimilarityRankerTest, NeverReturnsTheSeedAndPutsTheBestFirst) {
    const auto seed = song("seed", "A", "Pop", 120, 0.8);
    std::vector<TrackFeatures> pool{seed, song("far", "Z", "Metal", 200, 0.1), song("near", "A", "Pop", 120, 0.8), song("mid", "B", "Pop", 118, 0.7)};
    SimilarityOptions options;
    options.count = 3;
    const auto picked = pickSimilar(seed, pool, options);
    ASSERT_EQ(picked.size(), 3u);
    EXPECT_EQ(picked[0], "near");
    EXPECT_EQ(picked[1], "mid");
    EXPECT_EQ(std::count(picked.begin(), picked.end(), "seed"), 0);
}

TEST(SimilarityRankerTest, OneArtistIsKeptFromTakingOverThePlaylist) {
    const auto seed = song("seed", "A", "Pop");
    std::vector<TrackFeatures> pool;
    for (int i = 0; i < 10; ++i) pool.push_back(song("a" + std::to_string(i), "A", "Pop"));
    for (int i = 0; i < 6; ++i) pool.push_back(song("b" + std::to_string(i), "B" + std::to_string(i), "Pop"));
    SimilarityOptions options;
    options.count = 8;
    options.maxPerArtist = 2;
    const auto picked = pickSimilar(seed, pool, options);
    ASSERT_EQ(picked.size(), 8u);
    EXPECT_EQ(std::count_if(picked.begin(), picked.end(), [](const std::string& id) { return id[0] == 'a'; }), 2);
}


TEST(SimilarityRankerTest, DefaultPlaylistKeepsSeedArtistAsMinority) {
    const auto seed = song("seed", "Anchor", "Afrobeats", 112, 0.75);
    std::vector<TrackFeatures> pool;
    for (int i = 0; i < 8; ++i) pool.push_back(song("anchor" + std::to_string(i), "Anchor", "Afrobeats", 112, 0.75));
    for (int i = 0; i < 8; ++i) pool.push_back(song("other" + std::to_string(i), "Artist " + std::to_string(i), "Afrobeats", 110 + i % 4, 0.72));
    SimilarityOptions options;
    options.count = 8;
    const auto picked = pickSimilar(seed, pool, options);
    ASSERT_EQ(picked.size(), 8u);
    const int sameArtist = static_cast<int>(std::count_if(picked.begin(), picked.end(), [](const std::string& id) { return id.rfind("anchor", 0) == 0; }));
    EXPECT_LE(sameArtist, 2);
    EXPECT_GE(8 - sameArtist, 6);
}

TEST(SimilarityRankerTest, ArtistBonusDoesNotOutweighMusicalSimilarity) {
    const auto seed = song("seed", "Anchor", "Afrobeats", 120, 0.8);
    const auto sameArtistPoorFit = song("same", "Anchor", "Rock", 190, 0.1);
    const auto otherArtistGoodFit = song("other", "Elsewhere", "Afrobeats", 121, 0.78);
    EXPECT_GT(similarityScore(seed, otherArtistGoodFit), similarityScore(seed, sameArtistPoorFit));
}

TEST(SimilarityRankerTest, ATinyLibraryStillFillsThePlaylist) {
    const auto seed = song("seed", "A", "Pop");
    std::vector<TrackFeatures> pool{song("a1", "A", "Pop"), song("a2", "A", "Pop"), song("a3", "A", "Pop"), song("a4", "A", "Pop")};
    SimilarityOptions options;
    options.count = 4;
    options.maxPerArtist = 1;
    EXPECT_EQ(pickSimilar(seed, pool, options).size(), 4u);
}

TEST(SimilarityRankerTest, AnotherSeedGivesAFreshPlaylistFromEquallyGoodSongs) {
    const auto seed = song("seed", "A", "Pop", 120);
    std::vector<TrackFeatures> pool;
    for (int i = 0; i < 40; ++i) pool.push_back(song("s" + std::to_string(i), "X" + std::to_string(i), "Pop", 120));
    SimilarityOptions one, two;
    one.count = two.count = 8;
    one.seed = 1;
    two.seed = 2;
    EXPECT_NE(pickSimilar(seed, pool, one), pickSimilar(seed, pool, two));
    EXPECT_EQ(pickSimilar(seed, pool, one), pickSimilar(seed, pool, one)) << "the same seed always gives the same playlist";
}

TEST(SimilarityRankerTest, SongsWithoutAnIdAreIgnoredAndAnEmptyPoolIsFine) {
    const auto seed = song("seed", "A", "Pop");
    EXPECT_TRUE(pickSimilar(seed, {}).empty());
    EXPECT_TRUE(pickSimilar(seed, {song("", "A", "Pop")}).empty());
}
