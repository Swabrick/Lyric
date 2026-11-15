#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// Integrated loudness measurement per ITU-R BS.1770-4 / EBU R128, the
/// standard behind "-23 LUFS" broadcast loudness and streaming-service
/// normalisation.
///
/// How it works (the 4 steps of the standard):
///   1. K-weighting: each channel passes through two filters that mimic
///      human hearing (a high-frequency shelf boost, then a low-frequency
///      roll-off).
///   2. Mean square energy is measured over overlapping 400 ms blocks
///      (a new block every 100 ms).
///   3. Channels are summed (surround channels count a little extra).
///   4. Gating: silent blocks (below -70 LUFS) are ignored, then blocks
///      more than 10 LU below the average of the rest are ignored too, so
///      long pauses don't drag the measurement down.
///
/// Usage: construct, feed interleaved float samples with process() in any
/// chunk sizes, then read integratedLoudness().
///
/// Channel layouts: 1 (mono) and 2 (stereo) are summed with equal weight;
/// 6 is treated as 5.1 in FFmpeg order (L R C LFE Ls Rs) with LFE ignored
/// and surrounds weighted +1.5 dB; any other count weights all channels 1.0.
class LoudnessMeter {
public:
    LoudnessMeter(int sampleRate, int channelCount);

    /// Feeds `frameCount` frames of interleaved samples (so the buffer
    /// holds frameCount * channelCount floats).
    void process(const float* interleaved, std::size_t frameCount);

    /// Integrated loudness in LUFS, or std::nullopt if nothing loud enough
    /// has been heard yet (pure silence, or less than 400 ms of audio).
    std::optional<double> integratedLoudness() const;

    /// Number of complete 400 ms measurement blocks so far.
    std::size_t blockCount() const { return blockPowers_.size(); }

    /// Loudness range (LRA, in LU) per EBU Tech 3342: the spread (10th to 95th percentile) of the short-term
    /// (3 s) loudness after gating. Empty when the audio is shorter than one short-term window.
    std::optional<double> loudnessRange() const;

    /// Forgets everything measured so far (keeps sample rate / channels).
    void reset();

private:
    // One biquad filter's coefficients (a0 normalised to 1).
    struct Coefficients {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    // Per-channel filter memory for the two K-weighting stages.
    struct ChannelState {
        std::array<double, 2> shelf{};     // stage 1 delay line
        std::array<double, 2> highpass{};  // stage 2 delay line
    };

    static double runBiquad(const Coefficients& c, std::array<double, 2>& z, double x);

    int channelCount_;
    Coefficients shelf_;
    Coefficients highpass_;
    std::vector<double> channelWeights_;
    std::vector<ChannelState> states_;

    // Energy is accumulated in 100 ms sub-blocks; every 4 consecutive
    // sub-blocks form one 400 ms block (that's the 75% overlap).
    std::size_t subBlockFrames_;
    std::size_t framesInSubBlock_ = 0;
    double subBlockEnergy_ = 0.0;
    std::array<double, 4> recentSubBlocks_{};
    std::size_t subBlocksSeen_ = 0;

    std::vector<double> blockPowers_;  // weighted mean-square per 400 ms block
    std::vector<double> subBlockPowers_;  // weighted mean-square per 100 ms sub-block (for the loudness range)
};

/// Gain in dB you must apply to a track measured at `measuredLufs` so it
/// plays at `targetLufs` (-23 is the EBU R128 broadcast target; -14 to
/// -16 is typical for music streaming).
double loudnessGainDb(double measuredLufs, double targetLufs = -23.0);

/// Converts a dB gain into a linear multiplier (+6.02 dB ~ x2).
double dbToLinear(double db);

/// Decodes the whole file at `path` (via AudioDecoder) through a
/// LoudnessMeter and returns its integrated loudness in LUFS. Returns
/// std::nullopt if the file can't be decoded or is silent.
///
/// Blocking and CPU-heavy: run it on a worker thread, once per track, and
/// cache the result (e.g. in the shuffle database).
std::optional<double> measureFileLoudness(const std::string& path);

} // namespace lyric::core
