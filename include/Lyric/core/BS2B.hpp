#pragma once

namespace lyric::core {

/// A simplified Bauer Stereo-to-Binaural (BS2B) crossfeed filter.
///
/// Hard-panned stereo recordings can feel fatiguing and unnatural on
/// headphones, because in real life your ears never hear a sound THAT
/// isolated to one side - some of it always reaches the other ear
/// (natural head crosstalk). BS2B approximates that: it low-pass filters
/// each channel (bass carries little directional information anyway, and
/// is where natural crosstalk mostly happens), blends a portion of that
/// low-frequency content into the opposite channel, then recombines it
/// with the untouched high-frequency content.
///
/// This is a simplified, from-scratch implementation inspired by Bauer's
/// original BS2B algorithm - not a port of the libbs2b library.
class BS2B {
public:
    /// How aggressively to crossfeed - mirrors libbs2b's well-known
    /// three-tier preset convention.
    enum class Preset {
        Weak,    ///< Subtle - for recordings only mildly hard-panned.
        Normal,  ///< The recommended default for most music.
        Strong,  ///< Noticeable - for very hard-panned older recordings.
    };

    /// Must be called before processing any audio, and again whenever the
    /// sample rate changes - this resets the filter's internal state.
    void prepare(double sampleRate, Preset preset = Preset::Normal);

    /// Processes `sampleCount` interleaved STEREO frames in place. This
    /// filter only makes sense for 2-channel audio - it does nothing
    /// useful (and isn't meant to be called) for mono or multichannel.
    void process(float* interleaved, int sampleCount);

private:
    double lowpassCoefficient_ = 0.0; // one-pole lowpass coefficient
    double crossfeedAmount_ = 0.0;    // 0 = no crossfeed, 1 = fully swapped

    // One-pole lowpass filter state, one per channel.
    double leftLowpassState_ = 0.0;
    double rightLowpassState_ = 0.0;
};

} // namespace lyric::core
