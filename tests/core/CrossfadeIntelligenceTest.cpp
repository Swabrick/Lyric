// Intelligent crossfades: the activity (vocal / percussion) analysis, the envelope library, the correlation-aware
// mixer and the style-aware planner.

#include "Lyric/core/ActivityAnalysis.hpp"
#include "Lyric/core/Crossfader.hpp"
#include "Lyric/core/TransitionEnvelope.hpp"
#include "Lyric/core/TransitionPlanner.hpp"
#include "support/SyntheticActivity.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <utility>
#include <vector>

using namespace lyric::core;
using namespace lyric::testing;

namespace {

ActivityProfile analyse(const Stereo& x, int rate, int channels = 2) {
    ActivityExtractor ex(rate, channels);
    ex.process(x.data(), x.size() / static_cast<std::size_t>(channels));
    return ex.finish();
}

double meanOf(const std::vector<float>& v) {
    double s = 0.0;
    for (float f : v) s += f;
    return v.empty() ? 0.0 : s / static_cast<double>(v.size());
}

using Ranges = std::vector<std::pair<double, double>>;

// A hand-made profile: vocals / drums active in the given ranges (seconds).
std::shared_ptr<const ActivityProfile> makeProfile(double duration, const Ranges& vocal, const Ranges& drums, float confidence = 0.9f) {
    auto p = std::make_shared<ActivityProfile>();
    const std::size_t n = static_cast<std::size_t>(duration / p->hopSeconds);
    p->vocal.assign(n, 0.05f);
    p->vocalConfidence.assign(n, confidence);
    p->percussion.assign(n, 0.05f);
    p->percussionConfidence.assign(n, confidence);
    auto fill = [&](std::vector<float>& v, const Ranges& r) {
        for (const auto& [a, b] : r) {
            for (std::size_t i = static_cast<std::size_t>(a / p->hopSeconds); i < n && static_cast<double>(i) * p->hopSeconds < b; ++i) v[i] = 0.9f;
        }
    };
    fill(p->vocal, vocal);
    fill(p->percussion, drums);
    p->finalize();
    return p;
}

TrackAnalysis song(double duration, std::shared_ptr<const ActivityProfile> profile, double bpm = 0.0, double energy = 0.5) {
    TrackAnalysis t;
    t.durationSeconds = duration;
    t.energy = energy;
    t.musical = std::move(profile);
    if (bpm > 0.0) {
        t.bpm = bpm;
        t.bpmConfidence = 0.9;
        t.beatPeriodSeconds = 60.0 / bpm;
        t.openingBeatSeconds = 0.31;
        // last beat on the grid before the end
        const double period = 60.0 / bpm;
        t.closingBeatSeconds = 0.31 + std::floor((duration - 0.31) / period) * period;
    }
    return t;
}

TransitionOptions balanced() {
    TransitionOptions o;
    o.intelligence = TransitionIntelligence::Balanced;
    return o;
}

// Independent check of a plan: how long do two lead vocals sound together (both gains audible)?
double vocalOverlapOf(const TransitionPlan& plan, const TrackAnalysis& out, const TrackAnalysis& in, double audible = 0.3) {
    double overlap = 0.0;
    for (double t = 0.0; t < plan.crossfadeSeconds; t += 0.05) {
        const EnvelopeGains g = evaluateEnvelope(plan.envelope, (t + 0.025) / plan.crossfadeSeconds);
        if (g.outgoing < audible || g.incoming < audible) continue;
        if (out.musical->vocalStateAt(plan.crossfadeStartSeconds + t) == ActivityState::Active &&
            in.musical->vocalStateAt(plan.incomingStartSeconds + t) == ActivityState::Active) {
            overlap += 0.05;
        }
    }
    return overlap;
}

void expectInside(const TransitionPlan& plan, const TrackAnalysis& out, const TrackAnalysis& in) {
    EXPECT_GE(plan.crossfadeSeconds, 0.05);
    EXPECT_GE(plan.crossfadeStartSeconds, -1e-9);
    EXPECT_LE(plan.crossfadeStartSeconds + plan.crossfadeSeconds, out.durationSeconds + 1e-6);
    EXPECT_GE(plan.incomingStartSeconds, -1e-9);
    EXPECT_LE(plan.incomingStartSeconds + plan.crossfadeSeconds, in.durationSeconds + 1e-6);
}

}  // namespace

// ---------------------------------------------------------------------------------------------- activity

TEST(ActivityAnalysisTest, ASungLineLooksVocalAndNotPercussive) {
    for (const int rate : {22050, 44100, 48000}) {
        const ActivityProfile p = analyse(makeVoice(rate, 16.0), rate);
        EXPECT_GT(meanOf(p.vocal), 0.7) << rate;
        EXPECT_GT(meanOf(p.vocalConfidence), 0.7) << rate;
        EXPECT_LT(meanOf(p.percussion), 0.25) << rate;
        EXPECT_GE(p.vocalPhrases.size(), 1u);
    }
}

TEST(ActivityAnalysisTest, AWideStereoPadIsNotAVocal) {
    const ActivityProfile p = analyse(makeWidePad(44100, 16.0), 44100);
    EXPECT_LT(meanOf(p.vocal), 0.4);
    EXPECT_TRUE(p.vocalPhrases.empty());
}

TEST(ActivityAnalysisTest, DrumsArePercussionAndNotVocal) {
    const ActivityProfile p = analyse(makeDrums(44100, 16.0), 44100);
    EXPECT_GT(meanOf(p.percussion), 0.6);
    EXPECT_LT(meanOf(p.vocal), 0.2);
}

TEST(ActivityAnalysisTest, ABassNoteAndNoiseAreNeither) {
    const ActivityProfile bass = analyse(makeBass(44100, 12.0), 44100);
    EXPECT_LT(meanOf(bass.vocal), 0.2);
    EXPECT_LT(meanOf(bass.percussion), 0.2);
    const ActivityProfile noise = analyse(makeNoise(44100, 12.0), 44100);
    EXPECT_LT(meanOf(noise.vocal), 0.2);
    EXPECT_LT(meanOf(noise.percussion), 0.3);
}

TEST(ActivityAnalysisTest, SilenceHasNoConfidenceAtAll) {
    const ActivityProfile p = analyse(makeSilence(44100, 10.0), 44100);
    EXPECT_LT(meanOf(p.vocalConfidence), 0.05);
    EXPECT_TRUE(p.vocalPhrases.empty());
    EXPECT_EQ(p.vocalStateAt(3.0), ActivityState::Unknown);   // not "silent": it simply cannot tell
}

TEST(ActivityAnalysisTest, AVoiceOverADrumKitIsStillAVoiceAndTheDrumsAreStillDrums) {
    Stereo mix = makeVoice(44100, 16.0);
    mixInto(mix, makeDrums(44100, 16.0), 0.8);
    const ActivityProfile p = analyse(mix, 44100);
    EXPECT_GT(meanOf(p.vocal), 0.5);
    EXPECT_GT(meanOf(p.percussion), 0.3);
    const ActivityProfile voiceOnly = analyse(makeVoice(44100, 16.0), 44100);
    EXPECT_GT(meanOf(p.percussion), meanOf(voiceOnly.percussion) + 0.2);
}

TEST(ActivityAnalysisTest, PhrasesAreFoundWithTheirStartsAndEnds) {
    Stereo song;
    append(song, makeVoice(44100, 10.0));
    append(song, makeSilence(44100, 10.0));
    append(song, makeVoice(44100, 10.0, 0.25, 7));
    const ActivityProfile p = analyse(song, 44100);
    ASSERT_EQ(p.vocalPhrases.size(), 2u);
    EXPECT_NEAR(p.vocalPhrases[0].startSeconds, 0.0, 1.0);
    EXPECT_NEAR(p.vocalPhrases[0].endSeconds, 10.0, 1.2);
    EXPECT_NEAR(p.vocalPhrases[1].startSeconds, 20.0, 1.2);
    EXPECT_NEAR(p.firstVocalSeconds, 0.0, 1.0);
    EXPECT_NEAR(p.lastVocalEndSeconds, 30.0, 1.5);
    EXPECT_EQ(p.vocalStateAt(5.0), ActivityState::Active);
    EXPECT_NE(p.vocalStateAt(15.0), ActivityState::Active);
    EXPECT_NEAR(p.nextVocalStart(11.0), 20.0, 1.2);
    EXPECT_NEAR(p.vocalEndFrom(5.0), 10.0, 1.2);
}

TEST(ActivityAnalysisTest, MonoMaterialCarriesLessConfidence) {
    const Stereo st = makeVoice(44100, 12.0);
    std::vector<float> mono(st.size() / 2);
    for (std::size_t i = 0; i < mono.size(); ++i) mono[i] = st[i * 2];
    ActivityExtractor ex(44100, 1);
    ex.process(mono.data(), mono.size());
    const ActivityProfile m = ex.finish();
    const ActivityProfile s = analyse(st, 44100);
    EXPECT_FALSE(m.stereoInformative);
    EXPECT_GT(meanOf(m.vocal), 0.5);
    EXPECT_LT(meanOf(m.vocalConfidence), meanOf(s.vocalConfidence));
}

TEST(ActivityAnalysisTest, BlockSizeDoesNotChangeTheAnswer) {
    const Stereo x = makeVoice(44100, 8.0);
    ActivityExtractor a(44100, 2), b(44100, 2);
    a.process(x.data(), x.size() / 2);
    for (std::size_t at = 0; at < x.size() / 2;) {
        const std::size_t n = std::min<std::size_t>(997, x.size() / 2 - at);
        b.process(x.data() + at * 2, n);
        at += n;
    }
    const ActivityProfile pa = a.finish(), pb = b.finish();
    ASSERT_EQ(pa.vocal.size(), pb.vocal.size());
    for (std::size_t i = 0; i < pa.vocal.size(); ++i) EXPECT_NEAR(pa.vocal[i], pb.vocal[i], 1e-4);
}

TEST(ActivityAnalysisTest, TheTimelinesAreCompact) {
    const ActivityProfile p = analyse(makeVoice(44100, 20.0), 44100);
    EXPECT_NEAR(static_cast<double>(p.vocal.size()), 100.0, 3.0);   // one value per 0.2 s
}

// ---------------------------------------------------------------------------------------------- envelopes

TEST(TransitionEnvelopeTest, EveryShapeStartsAtTheOutgoingSongAndEndsAtTheIncomingOne) {
    for (const EnvelopeSpec& spec : {EnvelopeSpec::equalPower(), EnvelopeSpec::smooth(), EnvelopeSpec::sCurve(), EnvelopeSpec::micro(),
                                     EnvelopeSpec::holdThenRelease(), EnvelopeSpec::staged(), EnvelopeSpec{EnvelopeType::EqualGain, 0, 0}}) {
        const EnvelopeGains a = evaluateEnvelope(spec, 0.0), b = evaluateEnvelope(spec, 1.0);
        EXPECT_NEAR(a.outgoing, 1.0f, 1e-6) << envelopeName(spec.type);
        EXPECT_NEAR(a.incoming, 0.0f, 1e-6) << envelopeName(spec.type);
        EXPECT_NEAR(b.outgoing, 0.0f, 1e-6) << envelopeName(spec.type);
        EXPECT_NEAR(b.incoming, 1.0f, 1e-6) << envelopeName(spec.type);
    }
}

TEST(TransitionEnvelopeTest, OutgoingNeverRisesIncomingNeverFallsAndEverythingIsFinite) {
    for (const EnvelopeSpec& spec : {EnvelopeSpec::equalPower(), EnvelopeSpec::smooth(), EnvelopeSpec::sCurve(), EnvelopeSpec::micro(),
                                     EnvelopeSpec::holdThenRelease(), EnvelopeSpec::staged(), EnvelopeSpec{EnvelopeType::EqualGain, 0, 0}}) {
        EnvelopeGains prev = evaluateEnvelope(spec, 0.0);
        for (int i = 1; i <= 2000; ++i) {
            const EnvelopeGains g = evaluateEnvelope(spec, i / 2000.0);
            ASSERT_TRUE(std::isfinite(g.outgoing) && std::isfinite(g.incoming));
            EXPECT_LE(g.outgoing, prev.outgoing + 1e-6f) << envelopeName(spec.type) << " at " << i;
            EXPECT_GE(g.incoming, prev.incoming - 1e-6f) << envelopeName(spec.type) << " at " << i;
            prev = g;
        }
    }
}

TEST(TransitionEnvelopeTest, TheEqualPowerFamilyKeepsTheTotalPowerConstant) {
    for (const EnvelopeSpec& spec : {EnvelopeSpec::equalPower(), EnvelopeSpec::smooth(), EnvelopeSpec::sCurve(), EnvelopeSpec::micro(),
                                     EnvelopeSpec::holdThenRelease(), EnvelopeSpec::staged()}) {
        for (int i = 0; i <= 500; ++i) {
            const EnvelopeGains g = evaluateEnvelope(spec, i / 500.0);
            EXPECT_NEAR(g.outgoing * g.outgoing + g.incoming * g.incoming, 1.0, 1e-5) << envelopeName(spec.type);
        }
    }
}

TEST(TransitionEnvelopeTest, EqualGainSumsToOne) {
    for (int i = 0; i <= 100; ++i) {
        const EnvelopeGains g = evaluateEnvelope({EnvelopeType::EqualGain, 0, 0}, i / 100.0);
        EXPECT_NEAR(g.outgoing + g.incoming, 1.0, 1e-6);
    }
}

TEST(TransitionEnvelopeTest, TheStagedShapeKeepsTheIncomingSongAQuietBedFirst) {
    const EnvelopeSpec staged = EnvelopeSpec::staged(0.5, 0.30);
    EXPECT_NEAR(evaluateEnvelope(staged, 0.5).incoming, 0.30, 0.01);
    EXPECT_LT(evaluateEnvelope(staged, 0.25).incoming, 0.30);
    const EnvelopeSpec hold = EnvelopeSpec::holdThenRelease(0.65, 0.12);
    EXPECT_GT(evaluateEnvelope(hold, 0.65).outgoing, 0.98);   // the outgoing song is still essentially at full level
    EXPECT_NEAR(evaluateEnvelope(hold, 0.65).incoming, 0.12, 0.01);
}

TEST(TransitionEnvelopeTest, TheEasedShapesStartAndEndWithoutAnAbruptSlope) {
    for (const EnvelopeSpec& spec : {EnvelopeSpec::smooth(), EnvelopeSpec::sCurve()}) {
        EXPECT_LT(evaluateEnvelope(spec, 0.01).incoming, 0.02) << envelopeName(spec.type);   // plain equal-power would be 0.016
        EXPECT_LT(evaluateEnvelope(spec, 0.99).outgoing, 0.02) << envelopeName(spec.type);
    }
}

TEST(TransitionEnvelopeTest, CorrelationCompensationKeepsAnIdenticalPairAtConstantPower) {
    for (int i = 0; i <= 100; ++i) {
        const EnvelopeGains base = evaluateEnvelope(EnvelopeSpec::equalPower(), i / 100.0);
        const EnvelopeGains fixed = correlationCompensated(base, 1.0);
        EXPECT_NEAR(fixed.outgoing + fixed.incoming, 1.0, 1e-5);   // two copies of one signal add in amplitude
    }
}

TEST(TransitionEnvelopeTest, CorrelationCompensationIsTheIdentityForUnrelatedSignalsAndAtTheEnds) {
    const EnvelopeGains mid = evaluateEnvelope(EnvelopeSpec::equalPower(), 0.5);
    EXPECT_EQ(correlationCompensated(mid, 0.0).outgoing, mid.outgoing);
    const EnvelopeGains start = correlationCompensated(evaluateEnvelope(EnvelopeSpec::equalPower(), 0.0), 1.0);
    EXPECT_NEAR(start.outgoing, 1.0f, 1e-6);
    EXPECT_NEAR(start.incoming, 0.0f, 1e-6);
    EXPECT_EQ(correlationCompensated(mid, std::nan("")).outgoing, mid.outgoing);
}

// ---------------------------------------------------------------------------------------------- the mixer

namespace {
// Mixes two mono sources through a Crossfader and returns the RMS of the mix in `windows` slices of the fade.
std::vector<double> fadeRms(const std::vector<float>& a, const std::vector<float>& b, bool aware, int rate, int windows) {
    Crossfader f;
    const int n = static_cast<int>(a.size());
    f.start(n, EnvelopeSpec::equalPower(), aware, rate);
    std::vector<double> rms(static_cast<std::size_t>(windows), 0.0);
    std::vector<int> counts(static_cast<std::size_t>(windows), 0);
    for (int i = 0; i < n; ++i) {
        float out = 0.0f;
        f.processFrame(&a[static_cast<std::size_t>(i)], &b[static_cast<std::size_t>(i)], &out, 1);
        const auto w = static_cast<std::size_t>(std::min(windows - 1, i * windows / n));
        rms[w] += static_cast<double>(out) * out;
        ++counts[w];
    }
    for (std::size_t w = 0; w < rms.size(); ++w) rms[w] = std::sqrt(rms[w] / std::max(1, counts[w]));
    return rms;
}
std::vector<float> tone(double hz, int rate, double seconds, double phase = 0.0) {
    std::vector<float> v(static_cast<std::size_t>(rate * seconds));
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(0.3 * std::sin(2.0 * 3.14159265358979 * hz * static_cast<double>(i) / rate + phase));
    return v;
}
}  // namespace

TEST(CrossfaderEnvelopeTest, TheDefaultStillBehavesExactlyAsBefore) {
    Crossfader f;
    f.start(1000);
    float o = 0.0f, i = 0.0f;
    f.currentGains(o, i);
    EXPECT_FLOAT_EQ(o, 1.0f);
    EXPECT_FLOAT_EQ(i, 0.0f);
    float in[1] = {1.0f}, out[1] = {1.0f}, mix[1];
    for (int k = 0; k < 500; ++k) f.processFrame(out, in, mix, 1);
    f.currentGains(o, i);
    EXPECT_NEAR(o, std::cos(3.14159265358979 / 4.0), 1e-5);
}

TEST(CrossfaderEnvelopeTest, TwoCopiesOfOneSongSwellWithoutCorrelationAwarenessAndStayLevelWith) {
    const int rate = 44100;
    const auto x = tone(440.0, rate, 4.0);
    const auto plain = fadeRms(x, x, false, rate, 8);
    const auto aware = fadeRms(x, x, true, rate, 8);
    const double plainSwell = 20.0 * std::log10(*std::max_element(plain.begin(), plain.end()) / plain.front());
    EXPECT_GT(plainSwell, 1.8);   // about +3 dB at the very middle (less in the 8-slice averages)
    // After the estimate has had a moment to settle, the aware mix stays within about 1 dB of where it started.
    double worst = 0.0;
    for (std::size_t w = 2; w < aware.size(); ++w) worst = std::max(worst, std::abs(20.0 * std::log10(aware[w] / aware.front())));
    EXPECT_LT(worst, 1.2);
}

TEST(CrossfaderEnvelopeTest, UnrelatedSongsAreLeftOnTheEqualPowerLaw) {
    const int rate = 44100;
    const auto a = tone(440.0, rate, 4.0), b = tone(587.3, rate, 4.0, 1.0);
    const auto plain = fadeRms(a, b, false, rate, 8);
    const auto aware = fadeRms(a, b, true, rate, 8);
    for (std::size_t w = 0; w < plain.size(); ++w) EXPECT_NEAR(aware[w], plain[w], 0.04 * plain[w] + 1e-4);
}

// ---------------------------------------------------------------------------------------------- bass hand-over

namespace {
double goertzelPower(const std::vector<float>& x, std::size_t from, std::size_t to, double hz, int rate) {
    const double w = 2.0 * 3.14159265358979 * hz / rate;
    double c = 0.0, s = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        c += x[i] * std::cos(w * static_cast<double>(i));
        s += x[i] * std::sin(w * static_cast<double>(i));
    }
    return (c * c + s * s) / static_cast<double>((to - from) * (to - from));
}
std::vector<float> sum2(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<float> r(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) r[i] = a[i] + b[i];
    return r;
}
std::vector<float> mixThrough(const std::vector<float>& out, const std::vector<float>& in, bool handover, int rate) {
    Crossfader f;
    f.start(static_cast<int>(out.size()), EnvelopeSpec::equalPower(), false, rate, handover);
    std::vector<float> mixed(out.size());
    for (std::size_t i = 0; i < out.size(); ++i) f.processFrame(&out[i], &in[i], &mixed[i], 1);
    return mixed;
}
}  // namespace

TEST(BassHandoverTest, OnlyOneBasslineIsHeardAtATime) {
    const int rate = 44100;
    const auto outgoing = sum2(tone(60.0, rate, 6.0), tone(1000.0, rate, 6.0));
    const auto incoming = sum2(tone(80.0, rate, 6.0, 0.7), tone(1500.0, rate, 6.0, 0.4));
    const auto mixed = mixThrough(outgoing, incoming, true, rate);
    const std::size_t n = mixed.size(), q = n / 4;
    const double early60 = goertzelPower(mixed, q / 2, q, 60.0, rate), early80 = goertzelPower(mixed, q / 2, q, 80.0, rate);
    const double late60 = goertzelPower(mixed, n - q, n - q / 2, 60.0, rate), late80 = goertzelPower(mixed, n - q, n - q / 2, 80.0, rate);
    EXPECT_LT(early80, 0.04 * early60) << "the incoming bass must wait";
    EXPECT_LT(late60, 0.04 * late80) << "the outgoing bass must be gone by the end";
    // Without the hand-over both basslines sound together in the middle.
    const auto plain = mixThrough(outgoing, incoming, false, rate);
    const double mid60 = goertzelPower(plain, 2 * q - q / 4, 2 * q + q / 4, 60.0, rate);
    const double mid80 = goertzelPower(plain, 2 * q - q / 4, 2 * q + q / 4, 80.0, rate);
    EXPECT_GT(std::min(mid60, mid80), 0.2 * std::max(mid60, mid80));
}

TEST(BassHandoverTest, EverythingAboveTheBassFollowsTheNormalEnvelope) {
    const int rate = 44100;
    const auto outgoing = sum2(tone(60.0, rate, 6.0), tone(1000.0, rate, 6.0));
    const auto incoming = sum2(tone(80.0, rate, 6.0, 0.7), tone(1500.0, rate, 6.0, 0.4));
    const auto with = mixThrough(outgoing, incoming, true, rate);
    const auto without = mixThrough(outgoing, incoming, false, rate);
    const std::size_t n = with.size();
    for (const double hz : {1000.0, 1500.0}) {
        const double a = goertzelPower(with, n / 3, n / 2, hz, rate), b = goertzelPower(without, n / 3, n / 2, hz, rate);
        EXPECT_NEAR(a / b, 1.0, 0.1) << hz << " Hz";
    }
}

TEST(BassHandoverTest, TheFadeStartsExactlyOnTheOutgoingSongAndEndsOnTheIncomingOne) {
    const int rate = 44100;
    const auto outgoing = sum2(tone(60.0, rate, 3.0), tone(1000.0, rate, 3.0));
    const auto incoming = sum2(tone(80.0, rate, 3.0, 0.7), tone(1500.0, rate, 3.0, 0.4));
    const auto mixed = mixThrough(outgoing, incoming, true, rate);
    for (std::size_t i = 0; i < 100; ++i) EXPECT_NEAR(mixed[i], outgoing[i], 2e-3) << i;   // (the incoming song has barely begun to enter)
    for (std::size_t i = mixed.size() - 200; i < mixed.size(); ++i) EXPECT_NEAR(mixed[i], incoming[i], 5e-3) << i;
}

TEST(BassHandoverTest, ThePlannerAsksForItOnlyWhenBothSongsDriveARhythm) {
    TransitionOptions o = balanced();
    o.length = TransitionLength::Long;
    const TrackAnalysis rhythmicA = song(200.0, makeProfile(200.0, {{10, 150}}, {{0, 200}}), 0.0, 0.8);
    const TrackAnalysis rhythmicB = song(200.0, makeProfile(200.0, {{40, 190}}, {{0, 200}}), 0.0, 0.8);
    const TransitionPlan both = planTransition(rhythmicA, rhythmicB, o);
    if (both.crossfadeSeconds >= 2.5) EXPECT_TRUE(both.bassHandover);
    const TrackAnalysis calmA = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.2), calmB = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.2);
    EXPECT_FALSE(planTransition(calmA, calmB, o).bassHandover);
    o.bassHandover = false;
    EXPECT_FALSE(planTransition(rhythmicA, rhythmicB, o).bassHandover);
}

// ---------------------------------------------------------------------------------------------- the planner

TEST(IntelligentPlannerTest, OffLeavesTheOlderPlannerInCharge) {
    const TrackAnalysis a = song(200.0, nullptr, 120.0), b = song(200.0, nullptr, 121.0);
    const TransitionPlan plan = planTransition(a, b, TransitionOptions{});
    EXPECT_EQ(plan.style, TransitionStyle::Legacy);
    EXPECT_TRUE(plan.label.empty());
}

TEST(IntelligentPlannerTest, ALongOutroVocalAndAnImmediateIncomingVocalNeverOverlap) {
    // The current song is singing until the very end; the next one starts with a vocal.
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{0, 200}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{0, 200}}, {}));
    for (const auto level : {TransitionIntelligence::Balanced, TransitionIntelligence::Strict}) {
        TransitionOptions o = balanced();
        o.intelligence = level;
        const TransitionPlan plan = planTransition(out, in, o);
        expectInside(plan, out, in);
        // Both are singing the whole way: the only honest answer is a brief clean handoff.
        EXPECT_LE(plan.crossfadeSeconds, o.microfadeSeconds + 0.05);
        EXPECT_EQ(plan.style, TransitionStyle::CleanHandoff);
        EXPECT_FALSE(plan.vocalSafe);
        EXPECT_FALSE(plan.label.empty());
    }
}

TEST(IntelligentPlannerTest, AnInstrumentalOutroAndAnInstrumentalIntroMayBlendForAWhileWithoutAVocalCollision) {
    // The current vocal ends at 170 s of 200; the next song has a 16 s instrumental intro.
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 170}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{16, 190}}, {}));
    const TransitionPlan plan = planTransition(out, in, balanced());
    expectInside(plan, out, in);
    EXPECT_GT(plan.crossfadeSeconds, 2.0);
    EXPECT_LE(vocalOverlapOf(plan, out, in), 0.05);
    EXPECT_TRUE(plan.vocalSafe);
    EXPECT_TRUE(plan.vocalsKnown);
}

TEST(IntelligentPlannerTest, TheFadeStartsAfterTheCurrentVocalIsFinishedOrTheNextVocalWaits) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 183}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{6, 190}}, {}));
    const TransitionPlan plan = planTransition(out, in, balanced());
    expectInside(plan, out, in);
    EXPECT_LE(vocalOverlapOf(plan, out, in), 0.05);
}

TEST(IntelligentPlannerTest, WithNoVocalAnalysisTheTransitionStaysShort) {
    const TrackAnalysis out = song(200.0, nullptr, 120.0), in = song(200.0, nullptr, 121.0);
    const TransitionPlan balancedPlan = planTransition(out, in, balanced());
    EXPECT_LE(balancedPlan.crossfadeSeconds, 2.0 + 1e-6);
    EXPECT_FALSE(balancedPlan.vocalsKnown);
    EXPECT_FALSE(balancedPlan.vocalSafe);
    TransitionOptions strict = balanced();
    strict.intelligence = TransitionIntelligence::Strict;
    EXPECT_LE(planTransition(out, in, strict).crossfadeSeconds, 1.0 + 1e-6);
}

TEST(IntelligentPlannerTest, ALowConfidenceAnalysisIsNotTrusted) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 170}}, {}, 0.15f));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{16, 190}}, {}, 0.15f));
    const TransitionPlan plan = planTransition(out, in, balanced());
    EXPECT_FALSE(plan.vocalsKnown);
    EXPECT_LE(plan.crossfadeSeconds, 2.0 + 1e-6);
}

TEST(IntelligentPlannerTest, BeatsAreLockedWhenTheTemposAgree) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 168}}, {{0, 200}}), 120.0, 0.7);
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{14, 190}}, {{0, 200}}), 122.0, 0.7);
    TransitionOptions o = balanced();
    o.length = TransitionLength::Long;
    const TransitionPlan plan = planTransition(out, in, o);
    expectInside(plan, out, in);
    EXPECT_TRUE(plan.beatLocked);
    EXPECT_EQ(plan.curve, CrossfadeCurve::BeatSynchronized);
    EXPECT_TRUE(plan.tempoMatched);
    EXPECT_NEAR(plan.incomingRate, 120.0 / 122.0, 0.002);
    // The fade starts exactly on an outgoing beat.
    const double beatsBack = (*out.closingBeatSeconds - plan.crossfadeStartSeconds) / out.beatPeriodSeconds;
    EXPECT_NEAR(beatsBack, std::round(beatsBack), 0.02);
    // ... and enters the incoming song on one of ITS beats.
    const double beatsIn = (plan.incomingStartSeconds - *in.openingBeatSeconds) / in.beatPeriodSeconds;
    EXPECT_NEAR(beatsIn, std::round(beatsIn), 0.02);
}

TEST(IntelligentPlannerTest, AFarTooDifferentTempoIsNotLocked) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 168}}, {}), 90.0);
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{14, 190}}, {}), 128.0);
    const TransitionPlan plan = planTransition(out, in, balanced());
    EXPECT_FALSE(plan.beatLocked);
    EXPECT_EQ(plan.incomingRate, 1.0);
}

TEST(IntelligentPlannerTest, TwoCalmInstrumentalPassagesMayBlendLongAndGently) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.2);
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.2);
    TransitionOptions o = balanced();
    o.length = TransitionLength::Long;
    const TransitionPlan plan = planTransition(out, in, o);
    expectInside(plan, out, in);
    EXPECT_GE(plan.crossfadeSeconds, 6.0);
    EXPECT_EQ(plan.style, TransitionStyle::Atmospheric);
}

TEST(IntelligentPlannerTest, ThePreferredLengthShapesTheChoice) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.3);
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {}, {}), 0.0, 0.3);
    TransitionOptions shortO = balanced(), longO = balanced();
    shortO.length = TransitionLength::Short;
    longO.length = TransitionLength::Long;
    EXPECT_LT(planTransition(out, in, shortO).crossfadeSeconds, planTransition(out, in, longO).crossfadeSeconds);
}

TEST(IntelligentPlannerTest, TwoRelentlesslyRhythmicSongsThatCannotBeLockedGetAShortHandoff) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {}, {{0, 200}}), 0.0, 0.8);
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {}, {{0, 200}}), 0.0, 0.8);
    const TransitionPlan plan = planTransition(out, in, balanced());
    expectInside(plan, out, in);
    EXPECT_LE(plan.crossfadeSeconds, 4.0);
}

TEST(IntelligentPlannerTest, TheEngineCanKeepThePlanAfterNowAndAfterTheIncomingSongsOwnStart) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 168}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{20, 190}}, {}));
    TransitionOptions o = balanced();
    o.earliestStartSeconds = 175.0;
    o.incomingEarliestEntrySeconds = 4.0;
    const TransitionPlan plan = planTransition(out, in, o);
    EXPECT_GE(plan.crossfadeStartSeconds, 175.0 - 1e-6);
    EXPECT_GE(plan.incomingStartSeconds, 4.0 - 1e-6);
    expectInside(plan, out, in);
}

TEST(IntelligentPlannerTest, ShortSongsGetShortTransitions) {
    const TrackAnalysis out = song(9.0, makeProfile(9.0, {}, {})), in = song(7.0, makeProfile(7.0, {}, {}));
    const TransitionPlan plan = planTransition(out, in, balanced());
    expectInside(plan, out, in);
    EXPECT_LE(plan.crossfadeSeconds, 3.5 + 1e-6);   // never more than half of either song
}

TEST(IntelligentPlannerTest, EverythingItPlansStaysInsideBothSongsAcrossManyRandomPairs) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    for (int n = 0; n < 150; ++n) {
        const double d1 = 20.0 + u(rng) * 300.0, d2 = 20.0 + u(rng) * 300.0;
        auto ranges = [&](double d) {
            Ranges r;
            double t = u(rng) * 20.0;
            while (t < d) { const double len = 5.0 + u(rng) * 40.0; r.push_back({t, std::min(d, t + len)}); t += len + 3.0 + u(rng) * 25.0; }
            return r;
        };
        const double bpm = u(rng) < 0.5 ? 0.0 : 80.0 + u(rng) * 70.0;
        const TrackAnalysis out = song(d1, makeProfile(d1, ranges(d1), ranges(d1)), bpm, u(rng));
        const TrackAnalysis in = song(d2, makeProfile(d2, ranges(d2), ranges(d2)), bpm > 0 ? bpm * (0.96 + 0.08 * u(rng)) : 0.0, u(rng));
        TransitionOptions o = balanced();
        o.intelligence = u(rng) < 0.5 ? TransitionIntelligence::Balanced : TransitionIntelligence::Strict;
        o.length = static_cast<TransitionLength>(static_cast<int>(u(rng) * 3.99));
        o.stylePreference = static_cast<TransitionStylePreference>(static_cast<int>(u(rng) * 3.99));
        const TransitionPlan plan = planTransition(out, in, o);
        expectInside(plan, out, in);
        ASSERT_TRUE(std::isfinite(plan.crossfadeSeconds) && std::isfinite(plan.crossfadeStartSeconds) && std::isfinite(plan.incomingStartSeconds));
        ASSERT_FALSE(plan.label.empty());
        if (plan.vocalSafe) EXPECT_LE(vocalOverlapOf(plan, out, in), 0.4 + 0.06) << "pair " << n;
    }
}

TEST(IntelligentPlannerTest, StrictNeverToleratesAVocalOverlapItCanAvoid) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 172}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{8, 190}}, {}));
    TransitionOptions o = balanced();
    o.intelligence = TransitionIntelligence::Strict;
    const TransitionPlan plan = planTransition(out, in, o);
    expectInside(plan, out, in);
    EXPECT_LE(vocalOverlapOf(plan, out, in), 0.06);
}

TEST(IntelligentPlannerTest, NamesAndSettingsRoundTrip) {
    for (const auto v : {TransitionIntelligence::Off, TransitionIntelligence::Balanced, TransitionIntelligence::Strict}) {
        EXPECT_EQ(parseTransitionIntelligence(transitionIntelligenceName(v)), v);
    }
    for (const auto v : {TransitionLength::Short, TransitionLength::Balanced, TransitionLength::Long, TransitionLength::Adaptive}) {
        EXPECT_EQ(parseTransitionLength(transitionLengthName(v)), v);
    }
    for (const auto v : {TransitionStylePreference::Automatic, TransitionStylePreference::VocalSafe, TransitionStylePreference::BeatLed,
                         TransitionStylePreference::Atmospheric}) {
        EXPECT_EQ(parseTransitionStylePreference(transitionStylePreferenceName(v)), v);
    }
    EXPECT_EQ(parseTransitionIntelligence("nonsense"), TransitionIntelligence::Off);
    EXPECT_EQ(parseTransitionIntelligence(nullptr), TransitionIntelligence::Off);
}

TEST(IntelligentPlannerTest, ThePlanExplainsItself) {
    const TrackAnalysis out = song(200.0, makeProfile(200.0, {{10, 170}}, {}));
    const TrackAnalysis in = song(200.0, makeProfile(200.0, {{16, 190}}, {}));
    const TransitionPlan plan = planTransition(out, in, balanced());
    EXPECT_FALSE(plan.summary.empty());
    EXPECT_NE(plan.label.find(" s"), std::string::npos);
    EXPECT_GT(plan.confidence, 0.2);
    EXPECT_LE(plan.confidence, 1.0);
}
