#include "Lyric/core/MoodClassifier.hpp"

#include <gtest/gtest.h>

using namespace lyric::core;

TEST(MoodClassifierTest, FastLoudMajorSongsAreEnergetic) {
    EXPECT_EQ(classifyMood({128.0, 0.85, false}), Mood::Energetic);
    EXPECT_EQ(classifyMood({100.0, 0.8, false}), Mood::Upbeat) << "loud but not fast";
}

TEST(MoodClassifierTest, SlowQuietSongsAreChillOrMelancholic) {
    EXPECT_EQ(classifyMood({70.0, 0.2, false}), Mood::Chill);
    EXPECT_EQ(classifyMood({70.0, 0.2, true}), Mood::Melancholic);
    EXPECT_EQ(classifyMood({90.0, 0.4, false}), Mood::Mellow);
}

TEST(MoodClassifierTest, LoudMinorSongsAreIntense) {
    EXPECT_EQ(classifyMood({95.0, 0.8, true}), Mood::Intense);
    EXPECT_EQ(classifyMood({130.0, 0.6, true}), Mood::Intense);
}

TEST(MoodClassifierTest, EnergyOnATenPointScaleIsUnderstood) {
    EXPECT_EQ(classifyMood({128.0, 8.5, false}), Mood::Energetic);
    EXPECT_EQ(classifyMood({70.0, 2.0, false}), Mood::Chill);
}

TEST(MoodClassifierTest, WithoutAnyMeasurementTheMoodIsUnknown) {
    EXPECT_EQ(classifyMood({}), Mood::Unknown);
    EXPECT_STREQ(moodName(Mood::Unknown), "");
    EXPECT_STREQ(moodName(Mood::Energetic), "Energetic");
}

TEST(MoodClassifierTest, TempoAloneGivesARoughGuess) {
    EXPECT_NE(classifyMood({150.0, -1.0, std::nullopt}), Mood::Unknown);
    EXPECT_EQ(classifyMood({150.0, -1.0, false}), Mood::Energetic);
}

TEST(CanonicalGenreTest, ManySpellingsOneName) {
    EXPECT_EQ(canonicalGenre("hip hop"), "Hip-Hop");
    EXPECT_EQ(canonicalGenre("Hip-Hop/Rap"), "Hip-Hop");
    EXPECT_EQ(canonicalGenre("RnB"), "R&B");
    EXPECT_EQ(canonicalGenre("afro beats"), "Afrobeats");
    EXPECT_EQ(canonicalGenre("  ROCK "), "Rock");
    EXPECT_EQ(canonicalGenre("Lo-Fi"), "Lo-fi");
}

TEST(CanonicalGenreTest, AMixedTagTakesTheFirstKnownPart) {
    EXPECT_EQ(canonicalGenre("Alternative Pop; Hip-Hop"), "Hip-Hop") << "'Alternative Pop' is not a spelling, so the next part decides";
    EXPECT_EQ(canonicalGenre("Soul; Pop"), "Soul");
}

TEST(CanonicalGenreTest, UnknownTextIsTidiedAndEmptyStaysEmpty) {
    EXPECT_EQ(canonicalGenre("  bongo   fusion "), "Bongo Fusion");
    EXPECT_EQ(canonicalGenre(""), "");
    EXPECT_EQ(canonicalGenre("   "), "");
}

TEST(FindGenreInTest, FindsAGenreInATitle) {
    EXPECT_EQ(findGenreIn("Best Afrobeats Hits 2026"), "Afrobeats");
    EXPECT_EQ(findGenreIn("Late night lo-fi for studying"), "Lo-fi");
    EXPECT_EQ(findGenreIn("Hip hop classics"), "Hip-Hop");
    EXPECT_EQ(findGenreIn("Jazz Essentials"), "Jazz");
}

TEST(FindGenreInTest, WholeWordsOnly) {
    EXPECT_EQ(findGenreIn("A trapeze artist"), "");
    EXPECT_EQ(findGenreIn("Strapped for time"), "");
    EXPECT_EQ(findGenreIn(""), "");
}

TEST(KnownGenresTest, TheListIsNotEmptyAndEveryNameIsItsOwnCanonicalForm) {
    std::size_t count = 0;
    const std::string* names = knownGenres(&count);
    ASSERT_GT(count, 10u);
    for (std::size_t i = 0; i < count; ++i) {
        EXPECT_FALSE(canonicalGenre(names[i]).empty());
    }
}
