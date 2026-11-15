#pragma once

#include "Lyric/core/Biquad.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lyric::core {

/// The version of the built-in bass profile table. Stored with saved settings so a future retune can be told
/// apart from an old save.
constexpr int kBassProfileVersion = 1;

/// What the Bass Studio page edits. Plain values; validated by sanitize().
struct BassSettings {
    bool enabled = false;
    std::string character = "balanced";  ///< neutral | balanced | deep | punch | subbass | warm | custom
    double intensity = 0.5;   ///< 0..1: how much of the character's shape is applied
    double focus = 0.0;       ///< -1..+1: moves the emphasis lower (-) or higher (+), within safe limits
    double punch = 0.0;       ///< 0..1: extra kick and attack (upper bass), low-mid mud held back
    double deep = 0.0;        ///< 0..1: extra lower-bass weight (low shelf)
    double sub = 0.0;         ///< 0..1: extra deepest bass (a bell near 40 Hz)
    bool subsonicProtection = true;  ///< a high-pass below the audible range whenever deep bass is boosted

    bool operator==(const BassSettings&) const = default;
};

/// Clamps everything into its valid range and falls back to "balanced" for an unknown character.
BassSettings sanitize(BassSettings settings);

struct BassCharacterInfo {
    std::string_view id;
    std::string_view name;
    std::string_view summary;
};
std::span<const BassCharacterInfo> bassCharacters();

/// One filter section as the bass stage wants it.
struct BassSection {
    double hz = 1000.0;
    double gainDb = 0.0;
    double q = 1.0;
};

/// The complete target of the bass stage: what settings stand for at one sample rate. Pure data, designed on the
/// control thread and handed to the audio thread.
struct BassTargets {
    static constexpr int kSections = 6;
    // 0: subsonic high-pass (hz = corner, gainDb unused; hz <= 0 = off)
    // 1: low shelf (character)   2: bell (character)   3: bell (punch)
    // 4: low-mid cut/lift        5: low shelf (deep) / bell (sub) combined as two more below
    std::array<BassSection, kSections> section{};
    BassTargets() { section[0].hz = 0.0; }  // the subsonic filter is OFF unless a design turns it on
    double sub = 0.0;  // sub-bass bell (separate stage 6)
    double subHz = 40.0;
    double maxBoostDb = 0.0;  ///< the highest point of the response (>= 0)
    bool active = false;
};

/// Works out the targets for `settings` at `sampleRate`. The total boost is capped (a validated limit per
/// character) by scaling all the boosts down together, measured on the real combined response.
BassTargets designBass(const BassSettings& settings, double sampleRate);

/// Human-readable result for the UI ("Up to +6.1 dB at 80 Hz"): the response of the targets at a frequency.
double bassResponseDb(const BassTargets& targets, double sampleRate, double hz);

/// The bass stage. Targets come from any thread (setTargets is lock-protected on the writer side and wait-free on
/// the audio side); process() runs on the audio thread, glides every parameter to its target (so a preset change
/// morphs instead of clicking), redesigns filters only when something moved, and allocates nothing.
class BassProcessor {
public:
    static constexpr int kStages = BassTargets::kSections + 1;

    void prepare(double sampleRate, int channelCount);

    /// Any thread.
    void setTargets(const BassTargets& targets);
    /// Any thread: forces the bass off (smoothly) without forgetting the settings (A/B comparison).
    void setBypass(bool bypass) { bypass_.store(bypass, std::memory_order_relaxed); }

    /// Audio thread.
    void process(float* interleaved, int frames);

    /// True while any bass filter is doing something (or still gliding back to nothing).
    bool isActive() const { return active_; }

    /// Audio thread (or when processing is stopped): the filters as they are now, for the headroom calculation.
    std::span<const BiquadCoeffs> coefficients() const { return {coeffs_.data(), coeffs_.size()}; }
    /// The filters the current targets will settle at.
    std::vector<BiquadCoeffs> targetCoefficients() const;
    double targetMaxBoostDb() const { return targetsCopy_.maxBoostDb; }

    /// Has the filter design changed since the last call? (audio thread)
    bool takeChanged() { const bool c = changed_; changed_ = false; return c; }

private:
    struct Param { double cur = 0.0; double tgt = 0.0; };
    struct StageParams { Param hz, gain; double q = 1.0; };

    void loadTargets();
    void redesign();
    static BiquadCoeffs design(int stage, double hz, double gainDb, double q, double sampleRate);

    double sampleRate_ = 48000.0;
    int channels_ = 2;

    // Writer side.
    std::mutex writeMutex_;
    std::atomic<std::uint32_t> seq_{0};
    BassTargets published_;

    // Audio side.
    BassTargets targetsCopy_;
    std::uint32_t seenSeq_ = 0;
    std::atomic<bool> bypass_{false};
    std::array<StageParams, kStages> params_{};
    std::array<BiquadCoeffs, kStages> coeffs_{};
    std::vector<std::array<BiquadState, kStages>> states_;
    bool active_ = false;
    bool changed_ = false;
};

}  // namespace lyric::core
