// Remembering analyses between runs: the text form, and the cache that uses it.

#include "Lyric/core/AnalysisSerialization.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
#include "support/SyntheticActivity.hpp"
#include "support/WavWriter.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace lyric::core;
namespace fs = std::filesystem;

namespace {

TrackAnalysis sample() {
    TrackAnalysis a;
    a.durationSeconds = 212.5;
    a.loudnessLufs = -13.2;
    a.peak = 0.93;
    a.truePeak = 0.99;
    a.loudnessRangeLu = 7.5;
    a.bpm = 123.4;
    a.bpmConfidence = 0.81;
    a.beatPeriodSeconds = 60.0 / 123.4;
    a.openingBeatSeconds = 0.42;
    a.closingBeatSeconds = 211.9;
    a.openingKey = KeyEstimate{MusicalKey{9, true}, 0.6};
    a.closingKey = KeyEstimate{MusicalKey{0, false}, 0.3};
    a.activity = 4.2;
    a.energy = 0.66;
    a.downbeatPhase = 2;
    a.downbeatConfidence = 0.45;
    a.barsPerPhrase = 8;
    a.phraseConfidence = 0.8;
    a.phraseStarts = {0.0, 16.0, 32.5, 48.25};
    auto p = std::make_shared<ActivityProfile>();
    const std::size_t n = 1000;
    for (std::size_t i = 0; i < n; ++i) {
        const bool voiced = (i / 100) % 2 == 0;
        p->vocal.push_back(voiced ? 0.9f : 0.05f);
        p->vocalConfidence.push_back(0.85f);
        p->percussion.push_back(i % 5 == 0 ? 0.8f : 0.1f);
        p->percussionConfidence.push_back(0.7f);
    }
    p->finalize();
    a.musical = p;
    return a;
}

}  // namespace

TEST(AnalysisSerializationTest, EverythingSurvivesARoundTrip) {
    const TrackAnalysis a = sample();
    const std::string text = serializeAnalysis(a);
    EXPECT_EQ(text.find('\n'), std::string::npos);
    EXPECT_EQ(text.find('|'), std::string::npos);
    const auto b = parseAnalysis(text);
    ASSERT_TRUE(b.has_value());
    EXPECT_NEAR(b->durationSeconds, a.durationSeconds, 1e-4);
    EXPECT_NEAR(*b->loudnessLufs, *a.loudnessLufs, 1e-4);
    EXPECT_NEAR(b->truePeak, a.truePeak, 1e-5);
    EXPECT_NEAR(*b->loudnessRangeLu, *a.loudnessRangeLu, 1e-4);
    EXPECT_NEAR(b->bpm, a.bpm, 1e-4);
    EXPECT_NEAR(*b->openingBeatSeconds, 0.42, 1e-5);
    ASSERT_TRUE(b->openingKey && b->closingKey);
    EXPECT_EQ(b->openingKey->key, a.openingKey->key);
    EXPECT_EQ(b->closingKey->key, a.closingKey->key);
    EXPECT_NEAR(b->openingKey->confidence, 0.6, 1e-4);
    EXPECT_NEAR(b->energy, a.energy, 1e-5);
    EXPECT_EQ(b->downbeatPhase, 2);
    EXPECT_EQ(b->barsPerPhrase, 8);
    EXPECT_NEAR(b->phraseConfidence, 0.8, 1e-4);
    ASSERT_EQ(b->phraseStarts.size(), 4u);
    EXPECT_NEAR(b->phraseStarts[2], 32.5, 0.01);
    ASSERT_TRUE(b->musical);
    EXPECT_EQ(b->musical->vocal.size(), a.musical->vocal.size());
    // The timelines are kept at 4 bits: close, not exact, and the same phrases come back.
    for (std::size_t i = 0; i < a.musical->vocal.size(); ++i) EXPECT_NEAR(b->musical->vocal[i], a.musical->vocal[i], 0.07f);
    EXPECT_EQ(b->musical->vocalPhrases.size(), a.musical->vocalPhrases.size());
}

TEST(AnalysisSerializationTest, MissingPiecesStayMissing) {
    TrackAnalysis a;
    a.durationSeconds = 10.0;
    const auto b = parseAnalysis(serializeAnalysis(a));
    ASSERT_TRUE(b.has_value());
    EXPECT_FALSE(b->loudnessLufs.has_value());
    EXPECT_FALSE(b->openingKey.has_value());
    EXPECT_FALSE(b->musical);
}

TEST(AnalysisSerializationTest, GarbageIsRefused) {
    EXPECT_FALSE(parseAnalysis("").has_value());
    EXPECT_FALSE(parseAnalysis("1;2;3").has_value());
    EXPECT_FALSE(parseAnalysis("0;-;0;0;-;0;0;0;-;-;-;-;0;0;-;-").has_value());   // no duration
    std::string bad = serializeAnalysis(sample());
    bad.replace(bad.rfind(':'), 1, "!");
    EXPECT_FALSE(parseAnalysis(bad).has_value());
}

TEST(AnalysisSerializationTest, ThePerSongSizeStaysSmall) {
    EXPECT_LT(serializeAnalysis(sample()).size(), 3000u);
}

TEST(TrackAnalysisStoreTest, ASecondRunReusesTheStoredAnalysisWithoutDecoding) {
    const fs::path wav = fs::temp_directory_path() / "lyric_store_a.wav";
    lyric::testing::writeFile(wav, lyric::testing::makeWavBytes(lyric::testing::makeVoice(22050, 8.0), 22050, 2));
    const std::string store = (fs::temp_directory_path() / "lyric_analysis_store_test.txt").string();
    fs::remove(store);
    TrackAnalysis first;
    {
        TrackAnalysisCache cache;
        cache.setStoreFile(store);
        cache.request(wav.string());
        ASSERT_EQ(cache.waitFor(wav.string(), std::chrono::seconds(60)), TrackAnalysisCache::State::Ready);
        first = *cache.get(wav.string());
        ASSERT_TRUE(first.musical);
    }
    {
        TrackAnalysisCache cache;
        cache.setStoreFile(store);
        cache.request(wav.string());
        EXPECT_EQ(cache.state(wav.string()), TrackAnalysisCache::State::Ready);   // at once: nothing was decoded
        const auto again = cache.get(wav.string());
        ASSERT_TRUE(again.has_value());
        EXPECT_NEAR(again->durationSeconds, first.durationSeconds, 1e-3);
        EXPECT_NEAR(*again->loudnessLufs, *first.loudnessLufs, 1e-3);
        ASSERT_TRUE(again->musical);
        EXPECT_EQ(again->musical->vocalPhrases.size(), first.musical->vocalPhrases.size());
    }
    // The file is replaced: the stored analysis must not be trusted.
    lyric::testing::writeFile(wav, lyric::testing::makeWavBytes(lyric::testing::makeWidePad(22050, 12.0), 22050, 2));
    {
        TrackAnalysisCache cache;
        cache.setStoreFile(store);
        cache.request(wav.string());
        ASSERT_EQ(cache.waitFor(wav.string(), std::chrono::seconds(60)), TrackAnalysisCache::State::Ready);
        EXPECT_NEAR(cache.get(wav.string())->durationSeconds, 12.0, 0.1);
    }
    fs::remove(wav);
    fs::remove(store);
}

TEST(TrackAnalysisStoreTest, AMovedOrCopiedFileIsRecognisedByItsContent) {
    const fs::path wav = fs::temp_directory_path() / "lyric_store_orig.wav";
    const fs::path copy = fs::temp_directory_path() / "lyric_store_copy.wav";
    lyric::testing::writeFile(wav, lyric::testing::makeWavBytes(lyric::testing::makeVoice(22050, 8.0), 22050, 2));
    fs::copy_file(wav, copy, fs::copy_options::overwrite_existing);
    const std::string store = (fs::temp_directory_path() / "lyric_analysis_store_fp.txt").string();
    fs::remove(store);
    {
        TrackAnalysisCache cache;
        cache.setStoreFile(store);
        cache.request(wav.string());
        ASSERT_EQ(cache.waitFor(wav.string(), std::chrono::seconds(60)), TrackAnalysisCache::State::Ready);
    }
    {
        // A different path and a different modification time, the same audio: no decoding.
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        fs::last_write_time(copy, fs::file_time_type::clock::now());
        TrackAnalysisCache cache;
        cache.setStoreFile(store);
        cache.request(copy.string());
        EXPECT_EQ(cache.state(copy.string()), TrackAnalysisCache::State::Ready);
    }
    fs::remove(wav);
    fs::remove(copy);
    fs::remove(store);
}

TEST(TrackAnalysisStoreTest, AGarbledOrOldStoreIsIgnored) {
    const std::string store = (fs::temp_directory_path() / "lyric_analysis_store_garbled.txt").string();
    {
        std::ofstream out(store);
        out << "nonsense\nA1|1|2|3;4|old version\nA5|x\nA5|1|2|fp|short|path\nA4|1|2|fp|old|path\n";
    }
    TrackAnalysisCache cache;
    cache.setStoreFile(store);
    EXPECT_EQ(cache.state("anything"), TrackAnalysisCache::State::NotRequested);
    fs::remove(store);
}
