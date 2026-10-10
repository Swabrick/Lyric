#pragma once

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

private:
    int durationSamples_ = 0;
    int elapsedSamples_ = 0;
};

} // namespace lyric::core
