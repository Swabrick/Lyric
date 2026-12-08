// Tests of the sound request: what is applied, what is clamped, and that a bad request changes nothing.

#include "json_min.hpp"
#include "library_rpc.hpp"
#include "sound_rpc.hpp"

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

using lyric_mobile::ISoundTarget;
using lyric_mobile::soundCall;

namespace {

class RecordingTarget final : public ISoundTarget {
public:
    void setEqBand(int band, double gainDb) override { eq[band] = gainDb; }
    void setCrossfeed(int preset) override { crossfeed = preset; }
    void setLoudness(const std::string& mode) override { loudness = mode; }
    void setCrossfadeSeconds(double seconds) override { crossfade = seconds; }
    void setMono(bool on) override { mono = on ? 1 : 0; }
    void setGapless(bool on) override { gapless = on ? 1 : 0; }

    std::map<int, double> eq;
    int crossfeed = -99;
    std::string loudness;
    double crossfade = -99;
    int mono = -1;
    int gapless = -1;
    bool untouched() const { return eq.empty() && crossfeed == -99 && loudness.empty() && crossfade == -99 && mono == -1 && gapless == -1; }
};

bool ok(const std::string& answer) { return answer.find("\"ok\":true") != std::string::npos; }

}  // namespace

TEST(SoundRpcTest, AppliesEveryFieldThatIsPresent) {
    RecordingTarget t;
    const std::string answer = soundCall(t, R"({"op":"apply","eq":[0,1,2,3,4,5,-1,-2,-3,-4],"loudness":"night",
        "crossfeed":2,"crossfadeSeconds":4.5,"mono":true,"gapless":false})");
    EXPECT_TRUE(ok(answer)) << answer;
    ASSERT_EQ(t.eq.size(), 10u);
    EXPECT_DOUBLE_EQ(t.eq[5], 5.0);
    EXPECT_DOUBLE_EQ(t.eq[9], -4.0);
    EXPECT_EQ(t.loudness, "night");
    EXPECT_EQ(t.crossfeed, 2);
    EXPECT_DOUBLE_EQ(t.crossfade, 4.5);
    EXPECT_EQ(t.mono, 1);
    EXPECT_EQ(t.gapless, 0);
}

TEST(SoundRpcTest, OnlyWhatIsSentIsApplied) {
    RecordingTarget t;
    EXPECT_TRUE(ok(soundCall(t, R"({"op":"apply","loudness":"strong"})")));
    EXPECT_EQ(t.loudness, "strong");
    EXPECT_TRUE(t.eq.empty());
    EXPECT_EQ(t.crossfeed, -99);
    EXPECT_EQ(t.mono, -1);
}

TEST(SoundRpcTest, ValuesAreClampedIntoTheirSafeRange) {
    RecordingTarget t;
    EXPECT_TRUE(ok(soundCall(t, R"({"op":"apply","eq":[99,-99,0,0,0,0,0,0,0,0],"crossfeed":9,"crossfadeSeconds":100})")));
    EXPECT_DOUBLE_EQ(t.eq[0], 12.0);
    EXPECT_DOUBLE_EQ(t.eq[1], -12.0);
    EXPECT_EQ(t.crossfeed, 3);
    EXPECT_DOUBLE_EQ(t.crossfade, 12.0);
    RecordingTarget u;
    EXPECT_TRUE(ok(soundCall(u, R"({"op":"apply","crossfeed":-5,"crossfadeSeconds":-3})")));
    EXPECT_EQ(u.crossfeed, 0);
    EXPECT_DOUBLE_EQ(u.crossfade, 0.0);
}

TEST(SoundRpcTest, ABadRequestChangesNothingAtAll) {
    for (const char* bad : {
             R"({"op":"apply","eq":[1,2,3],"loudness":"night"})",           // wrong number of bands
             R"({"op":"apply","eq":"flat","loudness":"night"})",             // not a list
             R"({"op":"apply","loudness":"night","crossfeed":"strong"})",    // crossfeed is not a number
             R"({"op":"apply","loudness":"ludicrous"})",                     // unknown mode
             R"({"op":"apply","crossfadeSeconds":"long","loudness":"off"})",
             R"({"op":"apply","eq":[1,2,3,4,5,6,7,8,9,"x"],"loudness":"off"})",
             R"({"op":"fly"})", "not json", "[]"}) {
        RecordingTarget t;
        const std::string answer = soundCall(t, bad);
        EXPECT_FALSE(ok(answer)) << bad;
        EXPECT_TRUE(t.untouched()) << bad;
    }
}

// ------------------------------------------------------------------ lyrics as JSON

TEST(LyricsJsonTest, SyncedLinesCarryTheirTimeInMilliseconds) {
    const auto lyrics = lyric::core::parseLyrics("[00:12.00]Hello\n[01:05.50]World \"quoted\"\n");
    ASSERT_TRUE(lyrics.has_value());
    const std::string out = lyric_mobile::lyricsJson(lyrics, "tags");
    const auto j = lyric_mobile::parseJson(out);
    ASSERT_TRUE(j.has_value());
    EXPECT_TRUE(j->flag("ok"));
    EXPECT_TRUE(j->flag("found"));
    EXPECT_TRUE(j->flag("synced"));
    EXPECT_EQ(j->str("source"), "tags");
    const auto& lines = j->find("lines")->array;
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0].integer("t"), 12000);
    EXPECT_EQ(lines[0].str("text"), "Hello");
    EXPECT_EQ(lines[1].integer("t"), 65500);
    EXPECT_EQ(lines[1].str("text"), "World \"quoted\"");
}

TEST(LyricsJsonTest, PlainTextLyricsAreNotSynced) {
    const auto lyrics = lyric::core::parseLyrics("first line\nsecond line\n");
    ASSERT_TRUE(lyrics.has_value());
    const auto j = lyric_mobile::parseJson(lyric_mobile::lyricsJson(lyrics, "tags"));
    ASSERT_TRUE(j.has_value());
    EXPECT_TRUE(j->flag("found"));
    EXPECT_FALSE(j->flag("synced"));
    EXPECT_EQ(j->find("lines")->array[0].integer("t", 0), -1);
}

TEST(LyricsJsonTest, NoLyricsIsAnHonestEmptyAnswer) {
    const auto j = lyric_mobile::parseJson(lyric_mobile::lyricsJson(std::nullopt, "tags"));
    ASSERT_TRUE(j.has_value());
    EXPECT_TRUE(j->flag("ok"));
    EXPECT_FALSE(j->flag("found"));
    EXPECT_EQ(j->str("source"), "none");
    EXPECT_TRUE(j->find("lines")->array.empty());
}

TEST(LyricsJsonTest, NonLatinLyricsSurvive) {
    const auto lyrics = lyric::core::parseLyrics("[00:01.00]\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF \xF0\x9F\x8E\xB5\n");
    ASSERT_TRUE(lyrics.has_value());
    const auto j = lyric_mobile::parseJson(lyric_mobile::lyricsJson(lyrics, "file"));
    ASSERT_TRUE(j.has_value());
    EXPECT_EQ(j->find("lines")->array[0].str("text"), "\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF \xF0\x9F\x8E\xB5");
}
