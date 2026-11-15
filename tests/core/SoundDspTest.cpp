// The new sound-path building blocks: true-peak measurement, the limiter, headroom, loudness gain rules, the bass
// stage and the combined chain. All on synthetic signals whose right answer is known.

#include "Lyric/core/BassProcessor.hpp"
#include "Lyric/core/HeadroomManager.hpp"
#include "Lyric/core/LoudnessNormalizer.hpp"
#include "Lyric/core/PeakLimiter.hpp"
#include "Lyric/core/PlaybackDsp.hpp"
#include "Lyric/core/TruePeak.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace lyric::core;

namespace {

constexpr double kPi = std::numbers::pi;

std::vector<float> sine(double hz, double amp, double sr, int frames, int ch = 2, double phase = 0.0) {
    std::vector<float> out(static_cast<std::size_t>(frames) * static_cast<std::size_t>(ch));
    for (int i = 0; i < frames; ++i) {
        const float v = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / sr + phase));
        for (int c = 0; c < ch; ++c) out[static_cast<std::size_t>(i) * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] = v;
    }
    return out;
}

double rms(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i) s += static_cast<double>(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(std::max<std::size_t>(1, to - from)));
}

double db(double lin) { return 20.0 * std::log10(std::max(lin, 1e-12)); }

// Brute-force inter-sample peak: 8x oversampling with a long windowed sinc (independent of the code under test).
double bruteTruePeak(const std::vector<float>& mono) {
    constexpr int kUp = 8, kHalf = 24;
    double peak = 0.0;
    for (std::size_t n = kHalf; n + kHalf + 1 < mono.size(); ++n) {
        for (int p = 0; p < kUp; ++p) {
            const double frac = static_cast<double>(p) / kUp;
            double acc = 0.0;
            for (int k = -kHalf + 1; k <= kHalf; ++k) {
                const double x = k - frac;
                const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                const double w = 0.5 + 0.5 * std::cos(kPi * x / kHalf);
                acc += mono[static_cast<std::size_t>(static_cast<long>(n) + k)] * sinc * w;
            }
            peak = std::max(peak, std::abs(acc));
        }
    }
    return peak;
}

std::vector<float> channel(const std::vector<float>& interleaved, int ch, int index) {
    std::vector<float> out;
    for (std::size_t i = static_cast<std::size_t>(index); i < interleaved.size(); i += static_cast<std::size_t>(ch)) out.push_back(interleaved[i]);
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------------------------- true peak

TEST(TruePeakTest, FindsThePeakBetweenSamples) {
    // A sine at a quarter of the sample rate, 45 degrees in: every sample is +-0.707 but the waveform reaches 1.0.
    const auto x = sine(12000.0, 1.0, 48000.0, 4000, 1, kPi / 4.0);
    TruePeakMeter m(1);
    m.process(x.data(), 4000);
    m.finish();
    EXPECT_NEAR(m.samplePeak(), 0.7071, 0.002);
    EXPECT_GT(m.truePeak(), 0.97);
    EXPECT_LT(m.truePeak(), 1.03);
}

TEST(TruePeakTest, AgreesWithABruteForceMeasurementOnProgramLikeAudio) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> phase(0.0, 6.28);
    std::vector<float> x(20000);
    const double f[5] = {110, 440, 1700, 5200, 9100};
    const double a[5] = {0.3, 0.25, 0.2, 0.15, 0.1};
    double ph[5];
    for (double& p : ph) p = phase(rng);
    for (std::size_t i = 0; i < x.size(); ++i) {
        double v = 0.0;
        for (int k = 0; k < 5; ++k) v += a[k] * std::sin(2.0 * kPi * f[k] * static_cast<double>(i) / 44100.0 + ph[k]);
        x[i] = static_cast<float>(v);
    }
    TruePeakMeter m(1);
    m.process(x.data(), x.size());
    m.finish();
    const double reference = bruteTruePeak(x);
    EXPECT_GE(m.truePeak(), m.samplePeak());
    EXPECT_NEAR(db(m.truePeak()), db(reference), 0.3);
}

TEST(TruePeakTest, StereoAndBlockSizeDoNotChangeTheResult) {
    const auto x = sine(12000.0, 0.9, 48000.0, 3000, 2, kPi / 4.0);
    TruePeakMeter whole(2);
    whole.process(x.data(), 3000);
    whole.finish();
    TruePeakMeter pieces(2);
    for (std::size_t at = 0; at < 3000;) {
        const std::size_t n = std::min<std::size_t>(113, 3000 - at);
        pieces.process(x.data() + at * 2, n);
        at += n;
    }
    pieces.finish();
    EXPECT_NEAR(whole.truePeak(), pieces.truePeak(), 1e-4);
}

// ---------------------------------------------------------------------------------------------- limiter

TEST(PeakLimiterTest, IsTransparentBelowTheCeiling) {
    PeakLimiter lim;
    lim.prepare(48000.0, 2);
    const auto in = sine(997.0, 0.5, 48000.0, 9600);
    auto out = in;
    lim.process(out.data(), 9600);
    const std::size_t d = lim.latencyFrames();
    ASSERT_GT(d, 0u);
    for (std::size_t i = 0; i + d < 9600; ++i) {
        ASSERT_EQ(out[(i + d) * 2], in[i * 2]) << "frame " << i;  // bit for bit, just later
    }
    EXPECT_EQ(lim.limitedFrames(), 0u);
}

TEST(PeakLimiterTest, NeverLetsAnythingPastTheCeiling) {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        PeakLimiter lim;
        LimiterSettings s;
        s.ceilingDbfs = -1.0;
        lim.prepare(rate, 2, s);
        // Quiet, then +12 dB over the ceiling, then quiet again: a worst case for a limiter.
        std::vector<float> in;
        for (const auto& [amp, secs] : {std::pair{0.2, 0.2}, {3.5, 0.3}, {0.2, 0.5}}) {
            const auto part = sine(1234.0, amp, rate, static_cast<int>(secs * rate));
            in.insert(in.end(), part.begin(), part.end());
        }
        auto out = in;
        lim.process(out.data(), out.size() / 2);
        const double ceiling = std::pow(10.0, -1.0 / 20.0);
        const double samplePeak = *std::max_element(out.begin(), out.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
        EXPECT_LE(std::abs(samplePeak), ceiling + 1e-4) << "rate " << rate;
        EXPECT_LE(bruteTruePeak(channel(out, 2, 0)), ceiling * 1.012) << "true peak at rate " << rate;
        EXPECT_GT(lim.takeMaxGainReductionDb(), 10.0);
    }
}

TEST(PeakLimiterTest, CatchesInterSamplePeaksThatSamplePeakOnlyWouldMiss) {
    PeakLimiter lim;
    LimiterSettings s;
    s.ceilingDbfs = -1.0;
    lim.prepare(48000.0, 1, s);
    // Samples at +-0.95 (under the ceiling of 0.891? no: over) - use a scaled intersample signal: samples +-0.8,
    // true peak 1.13: only a true-peak limiter turns this down.
    auto in = sine(12000.0, 1.13, 48000.0, 9600, 1, kPi / 4.0);
    auto out = in;
    lim.process(out.data(), 9600);
    const double ceiling = std::pow(10.0, -1.0 / 20.0);
    EXPECT_LE(bruteTruePeak(out), ceiling * 1.012);
}

TEST(PeakLimiterTest, ReleasesBackToUnityGain) {
    PeakLimiter lim;
    lim.prepare(48000.0, 2);
    auto loud = sine(500.0, 2.0, 48000.0, 4800);
    lim.process(loud.data(), 4800);
    EXPECT_GT(lim.gainReductionDb(), 3.0);
    auto quiet = sine(500.0, 0.1, 48000.0, 48000);
    lim.process(quiet.data(), 48000);
    EXPECT_LT(lim.gainReductionDb(), 0.05);
}

TEST(PeakLimiterTest, LinksTheChannelsSoTheImageDoesNotShift) {
    PeakLimiter lim;
    lim.prepare(48000.0, 2);
    // Loud left, quiet right: the right channel must be turned down by the same amount.
    std::vector<float> in(2 * 9600);
    for (int i = 0; i < 9600; ++i) {
        in[static_cast<std::size_t>(i) * 2] = static_cast<float>(3.0 * std::sin(2.0 * kPi * 300.0 * i / 48000.0));
        in[static_cast<std::size_t>(i) * 2 + 1] = static_cast<float>(0.1 * std::sin(2.0 * kPi * 300.0 * i / 48000.0));
    }
    auto out = in;
    lim.process(out.data(), 9600);
    const std::size_t d = lim.latencyFrames();
    for (int i = 4000; i < 4100; ++i) {
        const double l = out[static_cast<std::size_t>(i) * 2], r = out[static_cast<std::size_t>(i) * 2 + 1];
        const double li = in[static_cast<std::size_t>(i - static_cast<int>(d)) * 2], ri = in[static_cast<std::size_t>(i - static_cast<int>(d)) * 2 + 1];
        if (std::abs(li) > 0.5 && std::abs(ri) > 0.02) EXPECT_NEAR(l / li, r / ri, 1e-4);
    }
}

TEST(PeakLimiterTest, DisabledPassesEverythingThrough) {
    PeakLimiter lim;
    lim.prepare(48000.0, 2);
    lim.setEnabled(false);
    const auto in = sine(500.0, 2.0, 48000.0, 4800);
    auto out = in;
    lim.process(out.data(), 4800);
    const std::size_t d = lim.latencyFrames();
    EXPECT_EQ(out[(d + 100) * 2], in[100 * 2]);
}

// ---------------------------------------------------------------------------------------------- headroom

TEST(HeadroomManagerTest, FlatNeedsNoPreamp) {
    const BiquadCoeffs flat[2] = {BiquadCoeffs::identity(), BiquadCoeffs::identity()};
    EXPECT_NEAR(HeadroomManager::peakResponseDb(flat, 48000.0), 0.0, 1e-9);
    EXPECT_EQ(HeadroomManager::preampForBoost(0.0), 0.0);
    EXPECT_EQ(HeadroomManager::preampForBoost(0.04), 0.0);
}

TEST(HeadroomManagerTest, ABoostGetsAMatchingPreampPlusMargin) {
    const BiquadCoeffs one[1] = {BiquadCoeffs::peaking(48000.0, 1000.0, 1.41, 6.0)};
    const double boost = HeadroomManager::peakResponseDb(one, 48000.0);
    EXPECT_NEAR(boost, 6.0, 0.15);
    EXPECT_NEAR(HeadroomManager::preampForBoost(boost), -(boost + 0.5), 1e-9);
}

TEST(HeadroomManagerTest, OnlyCutsNeedNothing) {
    const BiquadCoeffs cut[1] = {BiquadCoeffs::peaking(48000.0, 1000.0, 1.41, -9.0)};
    EXPECT_NEAR(HeadroomManager::peakResponseDb(cut, 48000.0), 0.0, 0.05);
}

TEST(HeadroomManagerTest, OverlappingBoostsAddUp) {
    const BiquadCoeffs two[2] = {BiquadCoeffs::peaking(48000.0, 1000.0, 1.41, 6.0), BiquadCoeffs::peaking(48000.0, 1300.0, 1.41, 6.0)};
    const double both = HeadroomManager::peakResponseDb(two, 48000.0);
    EXPECT_GT(both, 8.5);  // more than either alone: the preamp must cover the SUM of the response, not the largest knob
}

// ---------------------------------------------------------------------------------------------- loudness rules

namespace {
TrackLoudnessInfo song(double lufs, double truePeakDb, double seconds = 200.0) {
    TrackLoudnessInfo t;
    t.integratedLufs = lufs;
    t.samplePeak = std::pow(10.0, truePeakDb / 20.0);
    t.truePeak = t.samplePeak;
    t.durationSeconds = seconds;
    t.complete = true;
    return t;
}
}  // namespace

TEST(LoudnessNormalizerTest, BringsASongToTheTarget) {
    const auto rules = resolveLoudness({LoudnessMode::Balanced});
    const auto g = computeLoudnessGain(song(-20.0, -6.0), rules);
    EXPECT_NEAR(g.wantedDb, 4.0, 1e-9);
    EXPECT_NEAR(g.appliedDb, 4.0, 1e-9);
    EXPECT_EQ(g.limit, GainLimit::None);
    const auto loud = computeLoudnessGain(song(-9.0, -0.5), rules);
    EXPECT_NEAR(loud.appliedDb, -7.0, 1e-9);
}

TEST(LoudnessNormalizerTest, BoostAndCutAreLimited) {
    const auto rules = resolveLoudness({LoudnessMode::Balanced});
    const auto quiet = computeLoudnessGain(song(-30.0, -20.0), rules);
    EXPECT_NEAR(quiet.appliedDb, 6.0, 1e-9);
    EXPECT_EQ(quiet.limit, GainLimit::BoostLimit);
    const auto loud = computeLoudnessGain(song(-1.0, -0.1), rules);
    EXPECT_NEAR(loud.appliedDb, -12.0, 1e-9);
    EXPECT_EQ(loud.limit, GainLimit::CutLimit);
}

TEST(LoudnessNormalizerTest, ABoostNeverPushesTheTruePeakPastTheCeiling) {
    const auto rules = resolveLoudness({LoudnessMode::Balanced});
    const auto g = computeLoudnessGain(song(-22.0, -3.0), rules);  // wants +6, but the peak is at -3 dBTP: room is 2 dB
    EXPECT_NEAR(g.appliedDb, 2.0, 1e-9);
    EXPECT_EQ(g.limit, GainLimit::PeakSafety);
    EXPECT_LE(g.predictedTruePeakDbtp, rules.ceilingDbtp + 1e-9);
}

TEST(LoudnessNormalizerTest, StrongMayLetTheLimiterTakeTheLastDecibels) {
    const auto balanced = computeLoudnessGain(song(-24.0, -3.0), resolveLoudness({LoudnessMode::Balanced}));
    const auto strong = computeLoudnessGain(song(-24.0, -3.0), resolveLoudness({LoudnessMode::Strong}));
    EXPECT_GT(strong.appliedDb, balanced.appliedDb);
}

TEST(LoudnessNormalizerTest, NightIsQuieterAndKeepsMoreMargin) {
    const auto night = resolveLoudness({LoudnessMode::Night});
    const auto balanced = resolveLoudness({LoudnessMode::Balanced});
    EXPECT_LT(night.targetLufs, balanced.targetLufs);
    EXPECT_LE(night.ceilingDbtp, -2.0);
}

TEST(LoudnessNormalizerTest, CustomValuesAreClamped) {
    LoudnessSettings s;
    s.mode = LoudnessMode::Custom;
    s.customTargetLufs = -3.0;
    s.customMaxBoostDb = 99.0;
    const auto r = resolveLoudness(s);
    EXPECT_GE(r.targetLufs, -30.0);
    EXPECT_LE(r.targetLufs, -8.0);
    EXPECT_LE(r.maxBoostDb, 12.0);
}

TEST(LoudnessNormalizerTest, SilenceAndUnmeasuredSongsGetNoGain) {
    const auto rules = resolveLoudness({LoudnessMode::Balanced});
    EXPECT_EQ(computeLoudnessGain(song(-80.0, -60.0), rules).appliedDb, 0.0);
    EXPECT_EQ(computeLoudnessGain(song(-80.0, -60.0), rules).limit, GainLimit::Unreliable);
    TrackLoudnessInfo none;
    EXPECT_EQ(computeLoudnessGain(none, rules).limit, GainLimit::NoMeasurement);
    EXPECT_EQ(computeLoudnessGain(song(-20.0, -6.0, 0.4), rules).limit, GainLimit::Unreliable);
}

TEST(LoudnessNormalizerTest, OffDoesNothing) {
    const auto g = computeLoudnessGain(song(-30.0, -20.0), resolveLoudness({LoudnessMode::Off}));
    EXPECT_EQ(g.appliedDb, 0.0);
    EXPECT_EQ(g.limit, GainLimit::Off);
}

TEST(LoudnessNormalizerTest, AlbumGainKeepsTheDifferencesBetweenSongs) {
    const auto rules = resolveLoudness({LoudnessMode::Balanced});
    const double album = rules.targetLufs - (-20.0);  // from the first song
    const auto second = computeLoudnessGain(song(-17.0, -8.0), rules, album);
    EXPECT_NEAR(second.appliedDb, 4.0, 1e-9);  // not -(-17 -> -16) = 1 dB: the same gain as the first song
}

TEST(LoudnessNormalizerTest, ModeNamesRoundTrip) {
    for (const auto m : {LoudnessMode::Off, LoudnessMode::Balanced, LoudnessMode::Strong, LoudnessMode::Night, LoudnessMode::Custom}) {
        EXPECT_EQ(parseLoudnessMode(loudnessModeName(m)), m);
    }
    EXPECT_EQ(parseLoudnessMode("nonsense"), LoudnessMode::Balanced);
}

TEST(LoudnessNormalizerTest, CombinedAlbumLoudnessIsAnEnergyMean) {
    const auto v = combineLoudness({{-20.0, 100.0}, {-20.0, 100.0}});
    ASSERT_TRUE(v.has_value());
    EXPECT_NEAR(*v, -20.0, 1e-9);
    const auto mix = combineLoudness({{-10.0, 100.0}, {-30.0, 100.0}});
    EXPECT_NEAR(*mix, -13.0, 0.05);  // dominated by the loud half
    EXPECT_FALSE(combineLoudness({}).has_value());
}

// ---------------------------------------------------------------------------------------------- bass

TEST(BassProcessorTest, DisabledMeansNothingHappens) {
    BassSettings s;
    s.enabled = false;
    EXPECT_FALSE(designBass(s, 48000.0).active);
}

TEST(BassProcessorTest, BalancedAddsLowEndAndLeavesTheRestAlone) {
    BassSettings s;
    s.enabled = true;
    s.character = "balanced";
    s.intensity = 1.0;
    const BassTargets t = designBass(s, 48000.0);
    ASSERT_TRUE(t.active);
    EXPECT_GT(bassResponseDb(t, 48000.0, 80.0), 2.5);
    EXPECT_LT(bassResponseDb(t, 48000.0, 80.0), 7.2);
    EXPECT_NEAR(bassResponseDb(t, 48000.0, 1000.0), 0.0, 0.3);
    EXPECT_NEAR(bassResponseDb(t, 48000.0, 10000.0), 0.0, 0.1);
}

TEST(BassProcessorTest, EveryCharacterAtEverySampleRateStaysUnderItsCap) {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        for (const auto& info : bassCharacters()) {
            BassSettings s;
            s.enabled = true;
            s.character = std::string(info.id);
            s.intensity = 1.0;
            s.punch = s.deep = s.sub = 1.0;
            s.focus = 1.0;
            const BassTargets t = designBass(s, rate);
            EXPECT_LE(t.maxBoostDb, 10.01) << info.id << " at " << rate;
            s.focus = -1.0;
            EXPECT_LE(designBass(s, rate).maxBoostDb, 10.01) << info.id << " at " << rate << " low focus";
        }
    }
}

TEST(BassProcessorTest, ZeroIntensityIsFlat) {
    BassSettings s;
    s.enabled = true;
    s.intensity = 0.0;
    EXPECT_LT(designBass(s, 48000.0).maxBoostDb, 0.05);
}

TEST(BassProcessorTest, SettingsAreSanitised) {
    BassSettings s;
    s.character = "nonsense";
    s.intensity = 9.0;
    s.focus = -9.0;
    s.sub = std::nan("");
    const BassSettings clean = sanitize(s);
    EXPECT_EQ(clean.character, "balanced");
    EXPECT_EQ(clean.intensity, 1.0);
    EXPECT_EQ(clean.focus, -1.0);
    EXPECT_EQ(clean.sub, 0.0);
}

TEST(BassProcessorTest, NothingActiveLeavesTheAudioUntouched) {
    BassProcessor bass;
    bass.prepare(48000.0, 2);
    const auto in = sine(100.0, 0.5, 48000.0, 4800);
    auto out = in;
    bass.process(out.data(), 4800);
    EXPECT_EQ(in, out);
    EXPECT_FALSE(bass.isActive());
}

TEST(BassProcessorTest, TurningItOnGlidesInWithoutAClick) {
    BassProcessor bass;
    bass.prepare(48000.0, 2);
    auto in = sine(100.0, 0.3, 48000.0, 48000);
    BassSettings s;
    s.enabled = true;
    s.intensity = 1.0;
    bass.setTargets(designBass(s, 48000.0));
    auto out = in;
    for (std::size_t at = 0; at + 256 <= 48000; at += 256) bass.process(out.data() + at * 2, 256);
    double maxStep = 0.0;
    std::size_t at = 0;
    for (std::size_t i = 1; i < 47872; ++i) {  // (the last 128 frames are not a whole block and are not processed)
        const double step = std::abs(out[i * 2] - out[(i - 1) * 2]);
        if (step > maxStep) { maxStep = step; at = i; }
    }
    EXPECT_LT(maxStep, 0.02) << "at frame " << at;              // a 100 Hz sine at 0.3 steps ~0.004 per sample
    EXPECT_GT(rms(out, 40000, 48000), rms(in, 40000, 48000) * 1.25);  // and it did add bass
}

TEST(BassProcessorTest, StaysStableOnNoiseAtEveryRate) {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        BassProcessor bass;
        bass.prepare(rate, 2);
        BassSettings s;
        s.enabled = true;
        s.character = "subbass";
        s.intensity = s.punch = s.deep = s.sub = 1.0;
        bass.setTargets(designBass(s, rate));
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> d(-0.5f, 0.5f);
        std::vector<float> buf(2 * 512);
        double peak = 0.0;
        for (int block = 0; block < 400; ++block) {
            for (float& v : buf) v = d(rng);
            bass.process(buf.data(), 512);
            for (float v : buf) {
                ASSERT_TRUE(std::isfinite(v));
                peak = std::max(peak, static_cast<double>(std::abs(v)));
            }
        }
        EXPECT_LT(peak, 8.0);
    }
}

// ---------------------------------------------------------------------------------------------- chain

TEST(PlaybackDspTest, AFlatChainChangesNothing) {
    PlaybackDsp dsp;
    dsp.prepare(48000.0, 2);
    const auto in = sine(997.0, 0.5, 48000.0, 4800);
    auto out = in;
    dsp.processTone(out.data(), 4800);
    dsp.processSafety(out.data(), 4800);
    const std::size_t d = dsp.latencyFrames();
    for (std::size_t i = 0; i + d < 4800; ++i) ASSERT_EQ(out[(i + d) * 2], in[i * 2]);
}

TEST(PlaybackDspTest, AutoHeadroomCancelsAnEqBoostAtItsPeak) {
    for (const bool automatic : {false, true}) {
        PlaybackDsp dsp;
        dsp.prepare(48000.0, 2);
        dsp.setAutoHeadroom(automatic);
        dsp.setEqBandGain(5, 12.0);  // 1 kHz
        const auto in = sine(1000.0, 0.1, 48000.0, 48000);
        auto out = in;
        for (std::size_t at = 0; at + 512 <= 48000; at += 512) dsp.processTone(out.data() + at * 2, 512);
        const double change = db(rms(out, 80000, 96000)) - db(rms(in, 80000, 96000));
        if (automatic) {
            EXPECT_NEAR(change, -0.5, 0.4);
        } else {
            EXPECT_NEAR(change, 12.0, 0.5);
        }
    }
}

TEST(PlaybackDspTest, EqChangesGlideInsteadOfJumping) {
    PlaybackDsp dsp;
    dsp.prepare(48000.0, 2);
    dsp.setEqBandGain(5, 12.0);
    const auto in = sine(1000.0, 0.1, 48000.0, 24000);
    auto out = in;
    for (std::size_t at = 0; at + 256 <= 24000; at += 256) dsp.processTone(out.data() + at * 2, 256);
    const double first = db(rms(out, 0, 480)) - db(rms(in, 0, 480));   // the first 10 ms
    const double last = db(rms(out, 40000, 48000)) - db(rms(in, 40000, 48000));
    EXPECT_LT(first, 5.0);
    EXPECT_NEAR(last, 12.0, 0.6);
}

TEST(PlaybackDspTest, TheLimiterKeepsAnythingUnderTheCeiling) {
    PlaybackDsp dsp;
    dsp.prepare(48000.0, 2);
    dsp.setLimiter(true, -1.0);
    dsp.setEqBandGain(5, 12.0);
    auto x = sine(1000.0, 0.9, 48000.0, 48000);
    for (std::size_t at = 0; at + 512 <= 48000; at += 512) {
        dsp.processTone(x.data() + at * 2, 512);
        dsp.processSafety(x.data() + at * 2, 512);
    }
    double peak = 0.0;
    for (std::size_t i = 6000; i < 47616 * 2; ++i) peak = std::max(peak, static_cast<double>(std::abs(x[i])));  // whole blocks only
    EXPECT_LE(peak, std::pow(10.0, -1.0 / 20.0) + 1e-3);
    EXPECT_EQ(dsp.sample().guardActivations, 0u);
}

TEST(PlaybackDspTest, MonoFoldsBeforeTheLimiter) {
    PlaybackDsp dsp;
    dsp.prepare(48000.0, 2);
    dsp.setMono(true);
    std::vector<float> x(2 * 1000);
    for (std::size_t i = 0; i < 1000; ++i) { x[i * 2] = 0.4f; x[i * 2 + 1] = -0.2f; }
    dsp.processSafety(x.data(), 1000);
    const std::size_t d = dsp.latencyFrames();
    EXPECT_NEAR(x[(d + 10) * 2], 0.1f, 1e-6);
    EXPECT_NEAR(x[(d + 10) * 2 + 1], 0.1f, 1e-6);
}

TEST(PlaybackDspTest, BassCompareKeepsTheTwoSidesAtAboutTheSameLoudness) {
    PlaybackDsp dsp;
    dsp.prepare(48000.0, 2);
    dsp.setAutoHeadroom(true);
    BassSettings s;
    s.enabled = true;
    s.intensity = 1.0;
    s.deep = 1.0;
    dsp.setBass(s);
    // Wideband material: the match is about typical music, not a single tone.
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> d(-0.2f, 0.2f);
    auto run = [&](bool off) {
        dsp.setBassCompareOff(off);
        std::vector<float> x(2 * 96000);
        for (float& v : x) v = d(rng);
        for (std::size_t at = 0; at + 512 <= 96000; at += 512) dsp.processTone(x.data() + at * 2, 512);
        return rms(x, 120000, 190000);
    };
    const double on = run(false);
    const double off = run(true);
    EXPECT_LT(std::abs(db(on) - db(off)), 3.0);
}
