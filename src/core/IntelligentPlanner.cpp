#include "Lyric/core/TransitionPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <sstream>
#include <vector>

namespace lyric::core {

// ------------------------------------------------------------------------------------------------ names

const char* transitionStyleName(TransitionStyle style) {
    switch (style) {
    case TransitionStyle::Legacy: return "Smooth blend";
    case TransitionStyle::VocalSafe: return "Vocal-safe handoff";
    case TransitionStyle::InstrumentalRunway: return "Instrumental runway";
    case TransitionStyle::BeatLocked: return "Beat-locked blend";
    case TransitionStyle::PercussionSafe: return "Rhythm-safe handoff";
    case TransitionStyle::Atmospheric: return "Atmospheric blend";
    case TransitionStyle::HarmonicGlide: return "Harmonic glide";
    case TransitionStyle::CleanHandoff: return "Clean handoff";
    }
    return "Smooth blend";
}

const char* transitionIntelligenceName(TransitionIntelligence v) {
    switch (v) {
    case TransitionIntelligence::Off: return "off";
    case TransitionIntelligence::Balanced: return "balanced";
    case TransitionIntelligence::Strict: return "strict";
    }
    return "off";
}
TransitionIntelligence parseTransitionIntelligence(const char* name) {
    if (name && std::strcmp(name, "balanced") == 0) return TransitionIntelligence::Balanced;
    if (name && std::strcmp(name, "strict") == 0) return TransitionIntelligence::Strict;
    return TransitionIntelligence::Off;
}
const char* transitionLengthName(TransitionLength v) {
    switch (v) {
    case TransitionLength::Short: return "short";
    case TransitionLength::Balanced: return "balanced";
    case TransitionLength::Long: return "long";
    case TransitionLength::Adaptive: return "adaptive";
    }
    return "balanced";
}
TransitionLength parseTransitionLength(const char* name) {
    if (name && std::strcmp(name, "short") == 0) return TransitionLength::Short;
    if (name && std::strcmp(name, "long") == 0) return TransitionLength::Long;
    if (name && std::strcmp(name, "adaptive") == 0) return TransitionLength::Adaptive;
    return TransitionLength::Balanced;
}
const char* transitionStylePreferenceName(TransitionStylePreference v) {
    switch (v) {
    case TransitionStylePreference::Automatic: return "auto";
    case TransitionStylePreference::VocalSafe: return "vocal";
    case TransitionStylePreference::BeatLed: return "beat";
    case TransitionStylePreference::Atmospheric: return "atmospheric";
    }
    return "auto";
}
TransitionStylePreference parseTransitionStylePreference(const char* name) {
    if (name && std::strcmp(name, "vocal") == 0) return TransitionStylePreference::VocalSafe;
    if (name && std::strcmp(name, "beat") == 0) return TransitionStylePreference::BeatLed;
    if (name && std::strcmp(name, "atmospheric") == 0) return TransitionStylePreference::Atmospheric;
    return TransitionStylePreference::Automatic;
}

namespace {

double foldedRatio(double outgoingBpm, double incomingBpm) {
    double ratio = incomingBpm / outgoingBpm;
    while (ratio > 1.5) ratio /= 2.0;
    while (ratio < 0.75) ratio *= 2.0;
    return ratio;
}

bool usableTempo(const TrackAnalysis& t, const TransitionOptions& o) {
    return t.bpm > 0.0 && t.bpmConfidence >= o.minTempoConfidence && t.beatPeriodSeconds > 0.0 &&
           t.openingBeatSeconds.has_value() && t.closingBeatSeconds.has_value();
}

// Phrase boundaries the analysis is confident about.
bool usablePhrases(const TrackAnalysis& t) { return t.phraseConfidence >= 0.3 && !t.phraseStarts.empty(); }

bool nearPhraseStart(const TrackAnalysis& t, double seconds, double tolerance = 0.08) {
    if (!usablePhrases(t)) return false;
    for (double s : t.phraseStarts) {
        if (std::abs(s - seconds) <= tolerance) return true;
    }
    return false;
}

bool usableProfile(const ActivityProfile* p) {
    return p != nullptr && !p->empty() && p->overallConfidence >= 0.40 && p->durationSeconds() > 2.0;
}

struct Beat {
    bool ok = false;
    double period = 0.0;      // the outgoing grid
    double incomingPeriod = 0.0;
    double incomingRate = 1.0;
    double closing = 0.0;
    double opening = 0.0;
    double confidence = 0.0;
};

struct Candidate {
    double start = 0.0;       // in the outgoing song
    double duration = 0.0;
    double entry = 0.0;       // in the incoming song
    EnvelopeSpec envelope;
    bool locked = false;
    bool phrase = false;       // the fade starts on a phrase boundary of the outgoing song
    bool entryPhrase = false;  // ... and enters the incoming song on one of its phrase starts / a bar start
    double vocalConflict = 0.0;
    double percConflict = 0.0;
    double score = -1e9;
    double cutEarly = 0.0;
};

double stateWeight(ActivityState s, double unknownWeight) {
    switch (s) {
    case ActivityState::Active: return 1.0;
    case ActivityState::Silent: return 0.0;
    case ActivityState::Unknown: return unknownWeight;
    }
    return 0.0;
}

}  // namespace

TransitionPlan planIntelligentTransition(const TrackAnalysis& out, const TrackAnalysis& in, const TransitionOptions& o) {
    TransitionPlan plan;
    plan.outgoingGainDb = trackGainDb(out, o);
    plan.incomingGainDb = trackGainDb(in, o);

    const bool strict = o.intelligence == TransitionIntelligence::Strict;
    const double outDur = out.durationSeconds;
    const double inDur = in.durationSeconds;
    const ActivityProfile* po = out.musical.get();
    const ActivityProfile* pi = in.musical.get();
    const bool vocalsKnown = usableProfile(po) && usableProfile(pi);
    const bool anyProfile = po != nullptr && pi != nullptr;
    const double unknownWeight = strict ? 0.7 : 0.4;
    const double maxOverlap = strict ? 0.0 : 0.4;

    // How long the transition could possibly be.
    double ceiling = o.maxCrossfadeSeconds;
    if (outDur > 0.0) ceiling = std::min(ceiling, outDur / 2.0);
    if (inDur > 0.0) ceiling = std::min(ceiling, inDur / 2.0);
    const double micro = std::min(o.microfadeSeconds, std::max(0.1, ceiling));
    // Without a reliable vocal analysis the planner cannot promise vocal safety, so it stays short.
    const double unknownCap = std::max(micro, strict ? o.conservativeSeconds * 0.5 : o.conservativeSeconds);
    if (o.vocalProtection && !vocalsKnown) {
        ceiling = std::min(ceiling, unknownCap);
    }

    // ---- tempo / beat grid ----
    Beat beat;
    std::ostringstream why;
    if (o.beatSync && usableTempo(out, o) && usableTempo(in, o)) {
        const double ratio = foldedRatio(out.bpm, in.bpm);
        if (std::abs(ratio - 1.0) <= o.maxTempoDifference) {
            beat.ok = true;
            beat.period = out.beatPeriodSeconds;
            beat.incomingPeriod = in.beatPeriodSeconds;
            beat.closing = *out.closingBeatSeconds;
            beat.opening = *in.openingBeatSeconds;
            beat.confidence = std::min(out.bpmConfidence, in.bpmConfidence);
            if (o.tempoSync && std::abs(ratio - 1.0) >= 0.003) beat.incomingRate = 1.0 / ratio;
        } else {
            why << "tempos differ too much to lock (" << std::lround(out.bpm) << " vs " << std::lround(in.bpm) << " BPM). ";
        }
    }

    // ---- harmony ----
    std::optional<bool> keysCompatible;
    if (o.harmonicAware && out.closingKey && in.openingKey && out.closingKey->confidence >= o.minKeyConfidence &&
        in.openingKey->confidence >= o.minKeyConfidence) {
        keysCompatible = harmonicallyCompatible(out.closingKey->key, in.openingKey->key);
        plan.keysCompatible = keysCompatible;
    }

    const double energyGap = std::abs(out.energy - in.energy);
    const double bothEnergy = 0.5 * (out.energy + in.energy);
    double wanted = o.preferredCrossfadeSeconds;
    switch (o.length) {
    case TransitionLength::Short: wanted = 2.5; break;
    case TransitionLength::Balanced: wanted = std::max(3.0, o.preferredCrossfadeSeconds); break;
    case TransitionLength::Long: wanted = 9.0; break;
    case TransitionLength::Adaptive: wanted = 7.0 - 4.0 * std::clamp(bothEnergy, 0.0, 1.0); break;
    }
    if (o.stylePreference == TransitionStylePreference::Atmospheric) wanted *= 1.6;
    if (keysCompatible && !*keysCompatible) wanted *= o.clashingKeyFadeFactor;
    wanted = std::clamp(wanted, micro, std::max(micro, ceiling));

    // ---- candidate durations ----
    std::vector<double> durations = {micro};
    for (double d : {1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 10.0, 12.0}) {
        if (d <= ceiling + 1e-9 && d >= std::min(o.minCrossfadeSeconds, ceiling) - 1e-9) durations.push_back(d);
    }
    if (std::find_if(durations.begin(), durations.end(), [&](double d) { return std::abs(d - wanted) < 0.05; }) == durations.end()) {
        durations.push_back(wanted);
    }

    const double entryBase = std::max(0.0, o.incomingEarliestEntrySeconds);
    const double startFloor = std::max(0.0, o.earliestStartSeconds);

    // ---- candidate fade starts in the outgoing song ----
    auto startsFor = [&](double d) {
        std::vector<double> starts;
        const double latest = outDur - d;
        starts.push_back(latest);
        for (double back : {0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 10.0, 14.0, 20.0}) starts.push_back(latest - back);
        if (usableProfile(po) && po->lastVocalEndSeconds >= 0.0) {
            // The fade can begin as the last lead vocal ends (or a little before, with the vocal fading under it).
            const double lv = po->lastVocalEndSeconds;
            for (double off : {-0.25 * d, 0.0, 0.2, 0.6}) starts.push_back(lv + off);
        }
        if (usablePhrases(out)) {
            // ... or on a phrase boundary of the song (a new section of the music begins there).
            for (double ps : out.phraseStarts) {
                if (ps > outDur - 45.0 && ps + d <= outDur + 1e-6) starts.push_back(ps);
            }
        }
        if (usableProfile(po)) {
            // ... or at the end of any earlier vocal phrase near the end of the song.
            for (const ActivitySegment& seg : po->vocalPhrases) {
                if (seg.endSeconds > outDur - 40.0) starts.push_back(seg.endSeconds);
            }
        }
        std::vector<double> valid;
        for (double s : starts) {
            if (s + d <= outDur + 1e-6 && s >= startFloor - 1e-6) valid.push_back(std::max(startFloor, s));
        }
        if (beat.ok) {
            // Also the same starts moved back onto the outgoing beat grid.
            const std::size_t n = valid.size();
            for (std::size_t i = 0; i < n; ++i) {
                const double steps = std::ceil((beat.closing - valid[i]) / beat.period - 1e-9);
                const double snapped = beat.closing - steps * beat.period;
                if (snapped >= startFloor - 1e-6 && snapped + d <= outDur + 1e-6) valid.push_back(snapped);
            }
        }
        std::sort(valid.begin(), valid.end());
        valid.erase(std::unique(valid.begin(), valid.end(), [](double a, double b) { return std::abs(a - b) < 0.02; }), valid.end());
        return valid;
    };

    // ---- candidate entry points in the incoming song ----
    auto entriesFor = [&](double d) {
        std::vector<double> entries = {entryBase};
        if (beat.ok) {
            double first = beat.opening;
            if (first < entryBase) first += std::ceil((entryBase - first) / beat.incomingPeriod) * beat.incomingPeriod;
            entries.push_back(first);
            for (int bars : {1, 2, 4, 8}) entries.push_back(first + bars * 4.0 * beat.incomingPeriod);
        }
        if (in.downbeatPhase >= 0 && in.downbeatConfidence >= 0.15 && usableTempo(in, o)) {
            // The first bar line of the incoming song at or after its earliest entry, and a few bars on.
            const double bar = 4.0 * in.beatPeriodSeconds;
            double first = in.openingBeatSeconds.value_or(0.0) + in.downbeatPhase * in.beatPeriodSeconds;
            first -= std::floor(first / bar) * bar;
            if (first < entryBase) first += std::ceil((entryBase - first) / bar) * bar;
            for (int bars : {0, 1, 2, 4}) entries.push_back(first + bars * bar);
        }
        if (usablePhrases(in)) {
            // The first phrase start at or after the earliest entry (a song is entered at its start, not deep inside it).
            for (double ps : in.phraseStarts) {
                if (ps >= entryBase - 1e-6) {
                    entries.push_back(ps);
                    break;
                }
            }
        }
        if (usableProfile(pi) && pi->firstVocalSeconds >= 0.0) {
            // Enter later so the incoming vocal arrives after most of the fade (an instrumental runway).
            const double runway = pi->firstVocalSeconds - 0.75 * d;
            if (runway > entryBase) entries.push_back(runway);
        }
        std::vector<double> valid;
        for (double e : entries) {
            if (e >= entryBase - 1e-6 && e + d <= inDur + 1e-6) valid.push_back(e);
        }
        std::sort(valid.begin(), valid.end());
        valid.erase(std::unique(valid.begin(), valid.end(), [](double a, double b) { return std::abs(a - b) < 0.02; }), valid.end());
        return valid;
    };

    const std::vector<EnvelopeSpec> shapes = {EnvelopeSpec::smooth(), EnvelopeSpec::sCurve(), EnvelopeSpec::holdThenRelease(),
                                              EnvelopeSpec::staged()};
    const bool vocalBias = o.stylePreference == TransitionStylePreference::VocalSafe;
    const bool beatBias = o.stylePreference == TransitionStylePreference::BeatLed;
    const bool airBias = o.stylePreference == TransitionStylePreference::Atmospheric;

    auto evaluate = [&](Candidate& c) {
        // Overlap, 0.1 s at a time: how long do two lead vocals (or two driving rhythm parts) sound together?
        const double dt = 0.1;
        double vConflict = 0.0, pConflict = 0.0;
        double inVocalInFade = 0.0, outVocalInFade = 0.0;
        for (double t = 0.0; t < c.duration; t += dt) {
            const EnvelopeGains g = evaluateEnvelope(c.envelope, (t + 0.5 * dt) / c.duration);
            const double ot = c.start + t, it = c.entry + t;
            const double wo = (o.vocalProtection && usableProfile(po)) ? stateWeight(po->vocalStateAt(ot), unknownWeight) : 0.0;
            const double wi = (o.vocalProtection && usableProfile(pi)) ? stateWeight(pi->vocalStateAt(it), unknownWeight) : 0.0;
            if (wo > 0.5) outVocalInFade += dt;
            if (wi > 0.5) inVocalInFade += dt;
            const bool audible = g.outgoing >= o.audibleGain && g.incoming >= o.audibleGain;
            if (audible) {
                vConflict += dt * wo * wi;
                if (po && pi && po->percussionConfidenceAt(ot) >= 0.3f && pi->percussionConfidenceAt(it) >= 0.3f &&
                    po->percussionAt(ot) > 0.5f && pi->percussionAt(it) > 0.5f) {
                    pConflict += dt;
                }
            }
        }
        c.vocalConflict = vConflict;
        c.percConflict = pConflict * (c.locked ? 0.3 : 1.0);

        double s = 0.0;
        // Closeness to the wanted length (a short handoff is always allowed, but not always wanted).
        s -= 1.2 * std::abs(c.duration - wanted) / std::max(1.0, wanted);
        if (c.locked) s += beatBias ? 3.0 : 1.5;
        else if (beatBias && beat.ok) s -= 1.0;
        if (c.phrase) s += 0.8;
        if (c.entryPhrase && c.entry - entryBase < 1.0) s += 0.5;   // entering at the song's own first bar / phrase
        if (keysCompatible.has_value()) {
            s += *keysCompatible ? 0.6 : -0.8 * (c.duration / 6.0);
        }
        s -= 0.8 * energyGap;
        s -= 0.20 * c.cutEarly;                          // the outgoing song's own ending is worth something
        s -= 0.10 * std::max(0.0, c.entry - entryBase);  // so is the incoming song's own beginning
        s -= (vocalBias ? 12.0 : 6.0) * vConflict;
        s -= (airBias ? 3.5 : 2.5) * c.percConflict;
        if (vocalsKnown && vConflict <= 0.05 && (inVocalInFade > 0.0 || outVocalInFade > 0.0)) s += 0.5;  // a real handoff, done cleanly
        if (c.envelope.type == EnvelopeType::Staged && inVocalInFade <= 0.05 && c.entry > entryBase) s += 0.3;
        if (airBias && c.envelope.type == EnvelopeType::SCurve) s += 0.5;
        // Calm, vocal-free, rhythm-free passages may blend for a long time; anything busy should not.
        const bool calm = vocalsKnown && outVocalInFade < 0.05 && inVocalInFade < 0.05 && po->meanPercussion(c.start, c.start + c.duration) < 0.25f &&
                          pi->meanPercussion(c.entry, c.entry + c.duration) < 0.25f;
        if (calm && c.duration >= 6.0) s += 0.6;
        c.score = s;
    };

    std::vector<Candidate> pool;
    for (double d : durations) {
        const bool isMicro = d <= micro + 1e-9;
        const std::vector<double> starts = startsFor(d);
        const std::vector<double> entries = entriesFor(d);
        for (double s : starts) {
            for (double e : entries) {
                const bool onGrid = beat.ok && std::abs((beat.closing - s) / beat.period - std::round((beat.closing - s) / beat.period)) < 0.02;
                const double first = beat.ok ? beat.opening : 0.0;
                const bool entryOnGrid = beat.ok && e >= first - 1e-6 &&
                                         std::abs((e - first) / beat.incomingPeriod - std::round((e - first) / beat.incomingPeriod)) < 0.02;
                for (const EnvelopeSpec& shape : shapes) {
                    if (isMicro && shape.type != EnvelopeType::Smooth) continue;   // the short handoff has one shape
                    if (d < 3.0 && (shape.type == EnvelopeType::Staged || shape.type == EnvelopeType::HoldThenRelease)) continue;
                    Candidate c;
                    c.start = s;
                    c.duration = d;
                    c.entry = e;
                    c.envelope = isMicro ? EnvelopeSpec::micro() : shape;
                    c.locked = onGrid && entryOnGrid && !isMicro;
                    if (c.locked) {
                        const double barsBack = (beat.closing - s) / (4.0 * beat.period);
                        c.phrase = std::abs(barsBack - std::round(barsBack)) < 0.02;
                    }
                    if (nearPhraseStart(out, s)) c.phrase = true;
                    if (nearPhraseStart(in, e)) c.entryPhrase = true;
                    if (!c.entryPhrase && in.downbeatPhase >= 0 && in.downbeatConfidence >= 0.15 && usableTempo(in, o)) {
                        const double bar = 4.0 * in.beatPeriodSeconds;
                        const double offs = in.openingBeatSeconds.value_or(0.0) + in.downbeatPhase * in.beatPeriodSeconds;
                        const double q = (e - offs) / bar;
                        c.entryPhrase = std::abs(q - std::round(q)) < 0.02;   // on a bar line
                    }
                    c.cutEarly = std::max(0.0, (outDur - (s + d)));
                    evaluate(c);
                    pool.push_back(c);
                }
            }
        }
    }

    // Pick the best candidate that keeps lead vocals apart (when the analysis can tell).
    const bool protectVocals = o.vocalProtection && vocalsKnown;
    const Candidate* best = nullptr;
    for (const Candidate& c : pool) {
        if (protectVocals && c.vocalConflict > maxOverlap + 1e-9) continue;
        if (!best || c.score > best->score + 1e-9 || (std::abs(c.score - best->score) <= 1e-9 && c.duration < best->duration)) best = &c;
    }
    bool vocalFallback = false;
    Candidate fallback;
    if (!best) {
        // Nothing keeps the vocals apart for long: hand off briefly and cleanly at the best gap there is.
        vocalFallback = true;
        const Candidate* leastBad = nullptr;
        for (const Candidate& c : pool) {
            if (c.duration > micro + 1e-9) continue;
            if (!leastBad || c.vocalConflict < leastBad->vocalConflict - 1e-9 ||
                (std::abs(c.vocalConflict - leastBad->vocalConflict) <= 1e-9 && c.score > leastBad->score)) leastBad = &c;
        }
        if (leastBad) {
            fallback = *leastBad;
        } else {
            fallback.duration = micro;
            fallback.start = std::max(startFloor, outDur - micro);
            fallback.entry = entryBase;
            fallback.envelope = EnvelopeSpec::micro();
            evaluate(fallback);
        }
        best = &fallback;
    }

    const Candidate& c = *best;
    plan.crossfadeSeconds = c.duration;
    plan.crossfadeStartSeconds = c.start;
    plan.incomingStartSeconds = c.entry;
    plan.envelope = c.envelope;
    plan.correlationAware = o.correlationAware && c.duration > micro + 1e-9;
    // Two driving rhythm parts through an overlap of a few seconds: keep only one bassline / kick at a time.
    plan.bassHandover = o.bassHandover && c.duration >= 2.5 && po && pi &&
                        po->meanPercussion(c.start, c.start + c.duration) > 0.4f && pi->meanPercussion(c.entry, c.entry + c.duration) > 0.4f;
    plan.beatLocked = c.locked;
    plan.phraseAligned = c.phrase;
    plan.vocalsKnown = vocalsKnown;
    plan.expectedVocalOverlapSeconds = c.vocalConflict;
    // "Vocal-safe" is a promise: the analysis was reliable and the two lead vocals are (all but) never heard together.
    plan.vocalSafe = protectVocals && c.vocalConflict <= 0.05 && !vocalFallback;
    plan.curve = c.locked ? CrossfadeCurve::BeatSynchronized : CrossfadeCurve::EqualPower;
    if (c.locked) {
        plan.tempoMatched = true;
        plan.incomingRate = beat.incomingRate;
    }

    // ---- what to call it, and why ----
    const bool isMicro = c.duration <= micro + 1e-9;
    const double inVocalStart = usableProfile(pi) ? pi->firstVocalSeconds : -1.0;
    const bool incomingVocalWaits = usableProfile(pi) && inVocalStart >= 0.0 && inVocalStart - c.entry > 0.6 * c.duration;
    const bool outVocalInTail = usableProfile(po) && po->lastVocalEndSeconds >= 0.0 && po->lastVocalEndSeconds > c.start - 0.5;
    const bool rhythmBoth = po && pi && po->meanPercussion(c.start, c.start + c.duration) > 0.4f && pi->meanPercussion(c.entry, c.entry + c.duration) > 0.4f;
    const bool calm = vocalsKnown && !outVocalInTail && !incomingVocalWaits && po->meanPercussion(c.start, c.start + c.duration) < 0.25f &&
                      pi->meanPercussion(c.entry, c.entry + c.duration) < 0.25f;
    if (isMicro) {
        plan.style = TransitionStyle::CleanHandoff;
    } else if (calm && c.duration >= 6.0) {
        plan.style = TransitionStyle::Atmospheric;
    } else if (c.envelope.type == EnvelopeType::Staged && incomingVocalWaits) {
        plan.style = TransitionStyle::InstrumentalRunway;
    } else if (c.locked && rhythmBoth) {
        plan.style = TransitionStyle::BeatLocked;
    } else if (plan.vocalSafe && (outVocalInTail || incomingVocalWaits)) {
        plan.style = TransitionStyle::VocalSafe;
    } else if (rhythmBoth && c.percConflict < 0.3) {
        plan.style = TransitionStyle::PercussionSafe;
    } else if (c.locked) {
        plan.style = TransitionStyle::BeatLocked;
    } else if (keysCompatible.value_or(false) && c.duration >= 6.0) {
        plan.style = TransitionStyle::HarmonicGlide;
    } else {
        plan.style = vocalsKnown ? TransitionStyle::VocalSafe : TransitionStyle::CleanHandoff;
    }

    auto seconds = [](double v) {
        char buf[24];
        std::snprintf(buf, sizeof buf, "%.1f s", v);
        return std::string(buf);
    };
    std::ostringstream text;
    text << transitionStyleName(plan.style) << ": ";
    if (!anyProfile) {
        text << "no vocal analysis for these songs, so a short, careful handoff";
    } else if (!vocalsKnown) {
        text << "the vocal analysis is not reliable enough to overlap for long";
    } else if (vocalFallback) {
        text << "the two lead vocals would collide, so a clean cut-over at the best gap";
    } else if (incomingVocalWaits) {
        text << "the next song's vocal waits until the handoff";
    } else if (outVocalInTail) {
        text << "the fade begins as the current vocal finishes";
    } else if (plan.vocalSafe) {
        text << "no lead vocals overlap";
    }
    if (c.locked) text << (text.str().back() == ' ' ? "" : "; ") << "beats locked at " << std::lround(out.bpm) << " BPM" << (c.phrase ? " on a phrase" : "");
    text << ". " << seconds(c.duration) << " from " << seconds(c.start) << ".";
    if (!why.str().empty()) text << " (" << why.str() << ")";
    plan.summary = text.str();
    plan.label = std::string(transitionStyleName(plan.style)) + " \u00B7 " + seconds(c.duration);

    plan.confidence = std::clamp(0.25 + (vocalsKnown ? 0.35 * std::min(po->overallConfidence, pi->overallConfidence) : 0.0) +
                                     (c.locked ? 0.25 * beat.confidence : 0.0) + (keysCompatible ? 0.15 : 0.0), 0.0, 1.0);
    return plan;
}

}  // namespace lyric::core
