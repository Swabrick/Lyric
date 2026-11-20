#pragma once

#include "Lyric/core/TransitionEnvelope.hpp"

namespace lyric::core {

/// Computes equal-power crossfade gains and blends two audio streams
/// together over a fixed duration.
///
/// Equal-power (as opposed to a simple linear volume fade) keeps the
/// perceived loudness roughly constant through the middle of the
/// transition. A linear fade leaves a noticeable dip in the middle, where
/// both signals are simultaneously quiet - equal-power avoids that by
/// using a cosine/sine curve instead of a straight line, so the two
/// gains' squares always sum to 1.0 (constant total power).
class Crossfader {
public:
    /// durationSamples is PER CHANNEL - i.e. in frames, not in raw
    /// interleaved float count. Call this once when a crossfade begins.
    void start(int durationSamples);

    /// As above, with a chosen envelope shape. With `correlationAware`, the mixer also tracks how alike the two
    /// songs' waveforms are while they overlap and keeps the mix's power steady (see correlationCompensated):
    /// useful for remasters, covers and identical intros. `sampleRate` only sets how fast the estimate follows.
    void start(int durationSamples, const EnvelopeSpec& envelope, bool correlationAware = false, double sampleRate = 44100.0,
               bool bassHandover = false);

    /// True once start() has been called and the fade hasn't finished yet.
    bool isActive() const;

    /// Abandons a fade in progress (used when the user skips mid-fade).
    void reset();

    /// How many frames (not interleaved floats) remain in the fade.
    int remainingSamples() const;

    /// Blends one frame's worth of "outgoing" and "incoming" samples
    /// together and advances the fade by one frame. Call once per frame
    /// while isActive() is true. `channelCount` must match both input
    /// frames and the output frame.
    void processFrame(const float* outgoingFrame, const float* incomingFrame,
                       float* out, int channelCount);

    /// Returns the current (outgoingGain, incomingGain) pair WITHOUT
    /// advancing the fade - useful for tests and for driving a UI
    /// progress indicator.
    void currentGains(float& outgoingGain, float& incomingGain) const;

    /// With `bassHandover` the low end (below about 140 Hz) is handed over differently from the rest: the outgoing
    /// song keeps its bass for the first third of the fade, the incoming song's bass takes over in the last third, with
    /// a short swap in between. Two basslines (or two kicks) sounding together muddy the mix; this keeps just one of
    /// them at a time. Everything above that follows the envelope as usual.
    bool bassHandover() const { return bassHandover_; }

    /// The correlation estimate currently in use (0..1); 0 when correlation awareness is off.
    double correlation() const { return rho_; }

private:
    int durationSamples_ = 0;
    int elapsedSamples_ = 0;
    EnvelopeSpec envelope_ = EnvelopeSpec::equalPower();
    bool correlationAware_ = false;
    double statWeight_ = 0.0;     // how fast the running sums follow (per frame)
    double sumOut_ = 0.0, sumIn_ = 0.0, sumCross_ = 0.0;
    double rho_ = 0.0;
    bool bassHandover_ = false;
    double lowCoef_ = 0.0;
    static constexpr int kMaxChannels = 8;
    double lowOut_[kMaxChannels] = {};
    double lowIn_[kMaxChannels] = {};
};

} // namespace lyric::core
