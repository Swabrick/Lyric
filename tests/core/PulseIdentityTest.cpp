// Lyric Pulse, phase 1: recognising the same recording across uploads, and keeping real versions apart.

#include "Lyric/core/DuplicateResolver.hpp"
#include "Lyric/core/RecordingIdentity.hpp"
#include <gtest/gtest.h>

using namespace lyric::core;

namespace {

RecordingIdentity id(const std::string& title, const std::string& artist, std::int64_t ms = 0, const std::string& album = "", const std::string& isrc = "") {
    return makeIdentity({title, artist, album, isrc, ms});
}

TEST(PulseIdentityTest, DecorationsAreNotPartOfTheRecording) {
    const auto a = id("Drake - God's Plan (Official Audio)", "Drake");
    const auto b = id("God's Plan", "Drake - Topic");
    const auto c = id("God's Plan [Lyrics]", "DrakeVEVO");
    EXPECT_EQ(a.normalizedTitle, "gods plan");
    EXPECT_EQ(a.normalizedArtist, "drake");
    EXPECT_EQ(a.canonicalId, b.canonicalId);
    EXPECT_EQ(a.canonicalId, c.canonicalId);
    EXPECT_TRUE(a.versionLabel.empty());
}

TEST(PulseIdentityTest, FeaturedArtistsAreSeparatedFromTheTitle) {
    const auto a = id("SICKO MODE (Official Video) ft. Drake", "Travis Scott");
    EXPECT_EQ(a.normalizedTitle, "sicko mode");
    ASSERT_EQ(a.featuredArtists.size(), 1u);
    EXPECT_EQ(a.featuredArtists[0], "drake");

    const auto b = id("Young Thug - Hot ft. Gunna & Travis Scott [Official Music Video]", "Young Thug");
    EXPECT_EQ(b.normalizedTitle, "hot");
    EXPECT_EQ(b.normalizedArtist, "young thug");
    ASSERT_EQ(b.featuredArtists.size(), 2u);

    // The same song with and without a feature is one recording.
    EXPECT_EQ(id("Hot (feat. Gunna)", "Young Thug").canonicalId, id("Hot", "Young Thug").canonicalId);
}

TEST(PulseIdentityTest, VersionWordsMakeADifferentRecording) {
    const auto studio = id("Blinding Lights", "The Weeknd");
    EXPECT_NE(studio.canonicalId, id("Blinding Lights (Live)", "The Weeknd").canonicalId);
    EXPECT_NE(studio.canonicalId, id("Blinding Lights (Acoustic)", "The Weeknd").canonicalId);
    EXPECT_NE(studio.canonicalId, id("Blinding Lights (Sped Up)", "The Weeknd").canonicalId);
    EXPECT_NE(studio.canonicalId, id("Blinding Lights - Remastered 2011", "The Weeknd").canonicalId);
    EXPECT_NE(studio.canonicalId, id("Blinding Lights (Drake Remix)", "The Weeknd").canonicalId);
    EXPECT_NE(id("Blinding Lights (Slowed)", "The Weeknd").canonicalId, id("Blinding Lights (Sped Up)", "The Weeknd").canonicalId);
    // ...but they are all the same composition.
    EXPECT_EQ(studio.workId, id("Blinding Lights (Live)", "The Weeknd").workId);
    EXPECT_EQ(id("Blinding Lights - 2019 Remaster", "The Weeknd").versionLabel, "remastered");
    EXPECT_EQ(id("Blinding Lights (Official Live Video)", "The Weeknd").versionLabel, "live");
}

TEST(PulseIdentityTest, UnknownBracketsStayPartOfTheTitle) {
    EXPECT_NE(id("Intro (Interlude)", "Artist").canonicalId, id("Intro", "Artist").canonicalId);
    EXPECT_EQ(id("Song (Original Mix)", "Artist").canonicalId, id("Song", "Artist").canonicalId);
    EXPECT_EQ(id("Song (Album Version)", "Artist").canonicalId, id("Song", "Artist").canonicalId);
}

TEST(PulseIdentityTest, AccentsPunctuationAndCaseAreFoldedAway) {
    EXPECT_EQ(id("HALO", "Beyoncé").canonicalId, id("Halo", "Beyonce").canonicalId);
    EXPECT_EQ(normalizeText("Don't Stop Believin'"), "dont stop believin");
    EXPECT_EQ(normalizeText("Mike & Ike"), "mike and ike");
    EXPECT_EQ(id("Hello", "Adele").canonicalId, id("HELLO!!", "ADELE").canonicalId);
}

TEST(PulseIdentityTest, SeveralArtistsOnAChannelGiveOnePrimary) {
    const auto a = id("Bichota", "KAROL G, Judeline & rusowsky");
    EXPECT_EQ(a.normalizedArtist, "karol g");
    EXPECT_EQ(a.featuredArtists.size(), 2u);
}

TEST(PulseIdentityTest, DurationsAreRead) {
    EXPECT_EQ(parseDurationMs("3:21"), 201000);
    EXPECT_EQ(parseDurationMs("1:02:03"), 3723000);
    EXPECT_EQ(parseDurationMs("201"), 201000);
    EXPECT_EQ(parseDurationMs(""), 0);
    EXPECT_EQ(parseDurationMs("live"), 0);
}

TEST(PulseIdentityTest, ConfidenceReflectsHowMuchWasKnown) {
    const auto full = id("God's Plan", "Drake", 198000, "Scorpion", "USCM71800001");
    const auto bare = id("God's Plan", "");
    EXPECT_GT(full.identityConfidence, 0.9);
    EXPECT_LE(bare.identityConfidence, 0.45);
    EXPECT_FALSE(id("", "Drake").valid());
}

// ---------------------------------------------------------------- duplicates

TEST(PulseDuplicateTest, TheSameRecordingFromDifferentUploadsIsMerged) {
    const auto m = compareRecordings(id("God's Plan (Official Audio)", "Drake", 198000), id("God's Plan", "Drake - Topic", 198600));
    EXPECT_EQ(m.level, MatchLevel::High);
    EXPECT_EQ(m.reason, "same-recording");
}

TEST(PulseDuplicateTest, DifferentVersionsAreNeverMerged) {
    const auto live = compareRecordings(id("Song", "Artist", 200000), id("Song (Live)", "Artist", 200000));
    EXPECT_EQ(live.level, MatchLevel::None);
    EXPECT_EQ(live.reason, "different-version");
    EXPECT_EQ(compareRecordings(id("Song", "Artist", 200000), id("Song (Sped Up)", "Artist", 170000)).level, MatchLevel::None);
    EXPECT_EQ(compareRecordings(id("Song", "Artist", 200000), id("Song - Remastered", "Artist", 200000)).level, MatchLevel::None);
}

TEST(PulseDuplicateTest, ACoverByAnotherArtistIsNotTheOriginal) {
    const auto m = compareRecordings(id("Hallelujah", "Leonard Cohen", 280000), id("Hallelujah (Cover)", "Someone Else", 280000));
    EXPECT_EQ(m.level, MatchLevel::None);
    EXPECT_EQ(compareRecordings(id("Hallelujah", "Leonard Cohen", 280000), id("Hallelujah", "Jeff Buckley", 414000)).level, MatchLevel::None);
}

TEST(PulseDuplicateTest, ADifferentLengthLowersTheConfidence) {
    const auto close = compareRecordings(id("Song", "Artist", 200000), id("Song", "Artist", 201000));
    const auto far = compareRecordings(id("Song", "Artist", 200000), id("Song", "Artist", 320000));
    EXPECT_EQ(close.level, MatchLevel::High);
    EXPECT_LT(far.confidence, close.confidence);
    EXPECT_NE(far.level, MatchLevel::High) << "a much longer upload is probably another recording (an extended cut, a mashup)";
}

TEST(PulseDuplicateTest, OnlyAnIsrcIsCertain) {
    const auto a = id("Song", "Artist", 200000, "", "USABC1234567");
    const auto b = id("Song (Radio Edit)", "Artist", 150000, "", "USABC1234567");
    const auto m = compareRecordings(a, b);
    EXPECT_EQ(m.level, MatchLevel::High);
    EXPECT_EQ(m.reason, "isrc");
    EXPECT_TRUE(id("Song", "Artist", 0, "", "bad").isrc.empty()) << "a malformed ISRC is not trusted";
}

TEST(PulseDuplicateTest, WithoutAnArtistNothingIsConfirmed) {
    const auto m = compareRecordings(id("Song", "", 200000), id("Song", "Artist", 200000));
    EXPECT_NE(m.level, MatchLevel::High);
}

TEST(PulseDuplicateTest, SameWorkAndArtistCatchesVersionStacking) {
    EXPECT_TRUE(sameWorkAndArtist(id("Song", "Artist"), id("Song (Live)", "Artist")));
    EXPECT_FALSE(sameWorkAndArtist(id("Song", "Artist"), id("Song", "Other")));
}

TEST(PulseDuplicateTest, TheIndexMergesUploadsAndKeepsTheFirstId) {
    DuplicateIndex index;
    const auto first = index.resolve(id("God's Plan (Official Audio)", "Drake", 198000), {"youtube", "AAA"});
    EXPECT_FALSE(first.merged);
    const auto second = index.resolve(id("God's Plan", "Drake - Topic", 198400), {"youtube", "BBB"});
    EXPECT_TRUE(second.merged);
    EXPECT_EQ(second.canonicalId, first.canonicalId);
    EXPECT_EQ(index.recordingCount(), 1u);
    EXPECT_EQ(index.sourcesOf(first.canonicalId).size(), 2u);
    EXPECT_EQ(index.canonicalOf({"youtube", "BBB"}), first.canonicalId);
    // The same upload again resolves to itself.
    EXPECT_EQ(index.resolve(id("whatever", "x"), {"youtube", "AAA"}).canonicalId, first.canonicalId);
}

TEST(PulseDuplicateTest, ALiveTakeGetsItsOwnRecording) {
    DuplicateIndex index;
    const auto studio = index.resolve(id("Song", "Artist", 200000), {"youtube", "1"});
    const auto live = index.resolve(id("Song (Live)", "Artist", 230000), {"youtube", "2"});
    EXPECT_NE(studio.canonicalId, live.canonicalId);
    EXPECT_FALSE(live.merged);
}

TEST(PulseDuplicateTest, ADifferentRecordingWithTheSameNameDoesNotReuseTheId) {
    DuplicateIndex index;
    const auto a = index.resolve(id("Song", "Artist", 200000), {"youtube", "1"});
    const auto b = index.resolve(id("Song", "Artist", 410000), {"youtube", "2"});   // far longer: not the same recording
    EXPECT_NE(a.canonicalId, b.canonicalId);
    EXPECT_FALSE(b.merged);
    EXPECT_EQ(index.recordingCount(), 2u);
}

TEST(PulseDuplicateTest, UnidentifiableUploadsAreNeverMergedTogether) {
    DuplicateIndex index;
    const auto a = index.resolve(id("", "x"), {"youtube", "1"});
    const auto b = index.resolve(id("", "x"), {"youtube", "2"});
    EXPECT_NE(a.canonicalId, b.canonicalId);
}

} // namespace
