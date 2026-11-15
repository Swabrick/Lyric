#include "Lyric/core/BassProcessor.hpp"

#include "Lyric/core/HeadroomManager.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

namespace {

// The design table. These are STARTING VALUES from design intent, not measured tunings: final numbers need
// listening tests across devices and genres (see the spec, section 7.3). They are versioned (kBassProfileVersion).
struct Profile {
    std::string_view id;
    double shelfHz, shelfDb;          // low shelf
    double bellHz, bellDb, bellQ;     // bell
    double lowMidHz, lowMidDb, lowMidQ;  // low-mid trim/lift
    double subsonicHz;                // 0 = none
    double maxBoostDb;                // cap on the total
};

constexpr Profile kProfiles[] = {
    {"neutral",  100, 0.0,  60, 0.0, 0.9,  300,  0.0, 1.0,  0, 0.0},
    {"balanced", 110, 4.0,  60, 1.5, 0.9,  320, -0.5, 0.9, 24, 7.0},
    {"deep",      80, 3.5,  45, 3.0, 0.8,  300,  0.0, 1.0, 28, 9.0},
    {"punch",    130, 1.5,  95, 3.5, 1.2,  250, -1.5, 1.0, 25, 6.5},
    {"subbass",   70, 4.5,  40, 4.0, 0.9,  300,  0.0, 1.0, 30, 10.0},
    {"warm",     150, 3.0, 100, 0.5, 0.8,  350, -1.0, 0.9, 24, 6.0},
    {"custom",   110, 4.0,  60, 1.5, 0.9,  320, -0.5, 0.9, 24, 9.0},
};

constexpr BassCharacterInfo kInfo[] = {
    {"neutral", "Neutral", "No enhancement"},
    {"balanced", "Balanced", "Full but natural"},
    {"deep", "Deep", "More low-end weight"},
    {"punch", "Punch", "Tighter impact"},
    {"subbass", "Sub Bass", "The deepest bass"},
    {"warm", "Warm", "A rounded low end"},
    {"custom", "Custom", "Your own mix"},
};

const Profile& profileFor(std::string_view id) {
    for (const Profile& p : kProfiles) {
        if (p.id == id) return p;
    }
    return kProfiles[1];
}

constexpr double kMinCorner = 5.0;  // where the subsonic high-pass starts when it fades in (it does nothing there)

}  // namespace

BassSettings sanitize(BassSettings s) {
    bool known = false;
    for (const Profile& p : kProfiles) {
        known = known || p.id == s.character;
    }
    if (!known) s.character = "balanced";
    const auto unit = [](double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; };
    s.intensity = unit(s.intensity);
    s.punch = unit(s.punch);
    s.deep = unit(s.deep);
    s.sub = unit(s.sub);
    s.focus = std::isfinite(s.focus) ? std::clamp(s.focus, -1.0, 1.0) : 0.0;
    return s;
}

std::span<const BassCharacterInfo> bassCharacters() {
    return {kInfo, std::size(kInfo)};
}

namespace {

BiquadCoeffs sectionCoeffs(int stage, const BassSection& s, double sampleRate) {
    switch (stage) {
    case 0:  // subsonic high-pass
        return s.hz > kMinCorner + 0.01 ? BiquadCoeffs::highpass(sampleRate, s.hz, 0.6) : BiquadCoeffs::identity();
    case 1:  // low shelf (character)
    case 5:  // low shelf (deep)
        return BiquadCoeffs::lowShelf(sampleRate, s.hz, s.gainDb, 0.85);
    default:  // bells
        return BiquadCoeffs::peaking(sampleRate, s.hz, s.q, s.gainDb);
    }
}

double maxBoostOf(const BassTargets& t, double sampleRate) {
    std::vector<BiquadCoeffs> list;
    for (int i = 0; i < BassTargets::kSections; ++i) list.push_back(sectionCoeffs(i, t.section[static_cast<std::size_t>(i)], sampleRate));
    list.push_back(BiquadCoeffs::peaking(sampleRate, t.subHz, 0.9, t.sub));
    return HeadroomManager::peakResponseDb(list, sampleRate);
}

}  // namespace

BassTargets designBass(const BassSettings& raw, double sampleRate) {
    const BassSettings s = sanitize(raw);
    BassTargets t;
    if (!s.enabled) {
        return t;
    }
    const Profile& p = profileFor(s.character);
    const bool isCustom = s.character == "custom";
    // Focus moves the character's frequencies up to an octave lower or higher (clamped to a sensible bass range).
    const double focusScale = std::pow(2.0, s.focus * 0.75);
    const double shape = isCustom ? 1.0 : 1.0;  // custom starts from the balanced shape; the sliders do the rest
    const double k = s.intensity * shape;

    t.section[1] = {std::clamp(p.shelfHz * focusScale, 40.0, 220.0), p.shelfDb * k, 0.85};
    t.section[2] = {std::clamp(p.bellHz * focusScale, 30.0, 160.0), p.bellDb * k, p.bellQ};
    // Punch: the upper bass where a kick lives, with the low-mid mud held back as it grows.
    t.section[3] = {std::clamp(100.0 * std::sqrt(focusScale), 70.0, 150.0), 4.0 * s.punch, 1.2};
    t.section[4] = {p.lowMidHz, p.lowMidDb * k - 1.5 * s.punch, p.lowMidQ};
    // Deep: a lower shelf for weight.
    t.section[5] = {std::clamp(60.0 * focusScale, 35.0, 110.0), 4.5 * s.deep, 0.85};
    // Sub: the deepest audible bass.
    t.sub = 5.0 * s.sub;
    t.subHz = std::clamp(40.0 * std::sqrt(focusScale), 28.0, 70.0);

    // Subsonic protection: whenever the low end is being boosted, nothing below the audible range goes through.
    const double lowBoost = t.section[1].gainDb + t.section[2].gainDb + t.section[5].gainDb + t.sub;
    const double corner = p.subsonicHz > 0.0 ? p.subsonicHz : 24.0;
    t.section[0] = {s.subsonicProtection && lowBoost > 0.5 ? corner : 0.0, 0.0, 0.6};

    // The validated cap: if the real combined response goes over this character's limit, scale every boost down
    // together until it does not.
    t.maxBoostDb = maxBoostOf(t, sampleRate);
    const double cap = isCustom ? 9.0 : p.maxBoostDb;
    if (t.maxBoostDb > cap && t.maxBoostDb > 0.0) {
        for (int pass = 0; pass < 6 && t.maxBoostDb > cap + 0.01; ++pass) {
            const double scale = cap / t.maxBoostDb;
            for (int i = 1; i < BassTargets::kSections; ++i) {
                if (t.section[static_cast<std::size_t>(i)].gainDb > 0.0) t.section[static_cast<std::size_t>(i)].gainDb *= scale;
            }
            t.sub *= scale;
            t.maxBoostDb = maxBoostOf(t, sampleRate);
        }
    }
    t.active = true;
    return t;
}

double bassResponseDb(const BassTargets& t, double sampleRate, double hz) {
    double db = 0.0;
    for (int i = 0; i < BassTargets::kSections; ++i) {
        db += sectionCoeffs(i, t.section[static_cast<std::size_t>(i)], sampleRate).magnitudeDb(sampleRate, hz);
    }
    db += BiquadCoeffs::peaking(sampleRate, t.subHz, 0.9, t.sub).magnitudeDb(sampleRate, hz);
    return db;
}

// ------------------------------------------------------------------------------------------ processor

void BassProcessor::prepare(double sampleRate, int channelCount) {
    sampleRate_ = sampleRate;
    channels_ = channelCount;
    states_.assign(static_cast<std::size_t>(channelCount), {});
    params_ = {};
    for (auto& s : params_) {
        s.q = 1.0;
        s.hz.cur = s.hz.tgt = 1000.0;
    }
    params_[0].hz.cur = params_[0].hz.tgt = kMinCorner;  // the subsonic high-pass starts out doing nothing
    coeffs_.fill(BiquadCoeffs::identity());
    targetsCopy_ = BassTargets{};
    seenSeq_ = 0;
    seq_.store(0, std::memory_order_relaxed);
    active_ = false;
    changed_ = true;
    // Whatever was published before is re-read on the first block.
    seenSeq_ = ~0u;
}

void BassProcessor::setTargets(const BassTargets& targets) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    seq_.fetch_add(1, std::memory_order_acq_rel);  // odd: being written
    published_ = targets;
    seq_.fetch_add(1, std::memory_order_acq_rel);  // even: complete
}

void BassProcessor::loadTargets() {
    // A seqlock read: copy, and keep the copy only if no write overlapped it. Never waits: after a few tries the
    // previous targets simply stay for one more block.
    for (int attempt = 0; attempt < 4; ++attempt) {
        const std::uint32_t before = seq_.load(std::memory_order_acquire);
        if (before & 1u) {
            continue;
        }
        if (before == seenSeq_) {
            return;
        }
        BassTargets copy = published_;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (seq_.load(std::memory_order_relaxed) == before) {
            targetsCopy_ = copy;
            seenSeq_ = before;
            // Map the targets onto the stages: stage 6 is the sub bell.
            for (int i = 0; i < BassTargets::kSections; ++i) {
                const auto& s = targetsCopy_.section[static_cast<std::size_t>(i)];
                params_[static_cast<std::size_t>(i)].hz.tgt = i == 0 ? (s.hz > 0.0 ? s.hz : kMinCorner) : s.hz;
                params_[static_cast<std::size_t>(i)].gain.tgt = s.gainDb;
                params_[static_cast<std::size_t>(i)].q = s.q;
            }
            params_[6].hz.tgt = targetsCopy_.subHz;
            params_[6].gain.tgt = targetsCopy_.sub;
            params_[6].q = 0.9;
            return;
        }
    }
}

BiquadCoeffs BassProcessor::design(int stage, double hz, double gainDb, double q, double sampleRate) {
    BassSection s{hz, gainDb, q};
    if (stage == 6) {
        return BiquadCoeffs::peaking(sampleRate, hz, q, gainDb);
    }
    return sectionCoeffs(stage, s, sampleRate);
}

std::vector<BiquadCoeffs> BassProcessor::targetCoefficients() const {
    std::vector<BiquadCoeffs> out;
    for (int i = 0; i < BassTargets::kSections; ++i) out.push_back(sectionCoeffs(i, targetsCopy_.section[static_cast<std::size_t>(i)], sampleRate_));
    out.push_back(BiquadCoeffs::peaking(sampleRate_, targetsCopy_.subHz, 0.9, targetsCopy_.sub));
    return out;
}

void BassProcessor::redesign() {
    for (int i = 0; i < kStages; ++i) {
        const StageParams& p = params_[static_cast<std::size_t>(i)];
        const BiquadCoeffs c = design(i, p.hz.cur, p.gain.cur, p.q, sampleRate_);
        coeffs_[static_cast<std::size_t>(i)] = c;
        if (c.isIdentity()) {
            for (auto& ch : states_) ch[static_cast<std::size_t>(i)].reset();
        }
    }
    changed_ = true;
}

void BassProcessor::process(float* data, int frames) {
    if (frames <= 0) {
        return;
    }
    loadTargets();

    // Glide: every parameter closes on its target with a ~40 ms time constant, so a preset change morphs.
    const double alpha = 1.0 - std::exp(-static_cast<double>(frames) / (0.040 * sampleRate_));
    const bool forceOff = bypass_.load(std::memory_order_relaxed);
    bool moved = false;
    for (int i = 0; i < kStages; ++i) {
        StageParams& p = params_[static_cast<std::size_t>(i)];
        const double gainTarget = forceOff ? 0.0 : p.gain.tgt;
        // The subsonic stage glides its CORNER (from "nothing" at kMinCorner up), the others glide gain and frequency.
        const double hzTarget = (i == 0 && (forceOff || p.hz.tgt <= kMinCorner)) ? kMinCorner : p.hz.tgt;
        if (i != 0) {
            if (std::abs(gainTarget - p.gain.cur) > 1e-4) {
                p.gain.cur += (gainTarget - p.gain.cur) * alpha;
                if (std::abs(gainTarget - p.gain.cur) < 5e-4) p.gain.cur = gainTarget;
                moved = true;
            } else if (p.gain.cur != gainTarget) {
                p.gain.cur = gainTarget;
                moved = true;
            }
        }
        if (p.gain.cur != 0.0 || i == 0) {
            if (std::abs(hzTarget - p.hz.cur) > 1e-3) {
                p.hz.cur = std::exp(std::log(p.hz.cur) + (std::log(hzTarget) - std::log(p.hz.cur)) * alpha);
                if (std::abs(hzTarget - p.hz.cur) < 0.01) p.hz.cur = hzTarget;
                moved = true;
            }
        } else {
            p.hz.cur = hzTarget;  // a flat stage can move its frequency freely: it does nothing
        }
    }
    if (moved || changed_) {
        redesign();
    }

    bool any = false;
    for (const BiquadCoeffs& c : coeffs_) {
        any = any || !c.isIdentity();
    }
    active_ = any;
    if (!any) {
        return;  // all stages flat: the audio is left exactly as it is
    }
    for (int stage = 0; stage < kStages; ++stage) {
        const BiquadCoeffs& c = coeffs_[static_cast<std::size_t>(stage)];
        if (c.isIdentity()) {
            continue;
        }
        for (int ch = 0; ch < channels_; ++ch) {
            states_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(stage)].run(c, data + ch, frames, channels_);
        }
    }
}

}  // namespace lyric::core
