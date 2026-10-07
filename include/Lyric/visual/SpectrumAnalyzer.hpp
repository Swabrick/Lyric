#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace lyric::visual {

struct SpectrumOptions {
    std::size_t fftSize = 2048;     ///< Window length in frames (power of two is fastest).
    std::size_t bandCount = 64;     ///< Number of bars produced.
    double minFrequency = 40.0;     ///< Lowest bar starts here (Hz).
    double maxFrequency = 16000.0;  ///< Highest bar ends here (Hz).
    double floorDb = -80.0;         ///< Level that maps to an empty bar.
    double decay = 0.85;            ///< Bars fall to at most this fraction of their previous height per update().
};

/// Real-time spectrum analyser for the audio-reactive idle canvas
/// (Module 5): turns live PCM into a row of bar heights, like `cava`.
///
/// Typical use, once per video frame (60 FPS):
///     analyzer.push(latestSamples, frames, channels);
///     const auto& bars = analyzer.update();   // 0..1 per bar
///
/// Under the hood: the newest `fftSize` mono frames are windowed (Hann),
/// transformed with FFTW, and grouped into logarithmically spaced bands
/// (equal musical width, so bass doesn't hog the display). Each bar takes
/// the loudest bin in its band, converts it to decibels, and maps
/// [floorDb, 0 dB] onto [0, 1]. A sine wave of amplitude 1.0 reads 1.0.
///
/// Not thread-safe: call push() and update() from the same thread (hand
/// samples over from the audio thread through a ring buffer first).
class SpectrumAnalyzer {
public:
    explicit SpectrumAnalyzer(int sampleRate, SpectrumOptions options = {});
    ~SpectrumAnalyzer();

    SpectrumAnalyzer(const SpectrumAnalyzer&) = delete;
    SpectrumAnalyzer& operator=(const SpectrumAnalyzer&) = delete;

    /// Adds interleaved samples. Multi-channel input is averaged to mono.
    /// Only the most recent fftSize frames are kept.
    void push(const float* interleaved, std::size_t frameCount, int channelCount);

    /// Analyses the current window and returns one level (0..1) per band,
    /// smoothed with the decay option. The reference stays valid until the
    /// next update().
    const std::vector<float>& update();

    /// Centre frequency (Hz) of each band, ascending.
    const std::vector<double>& bandCenterFrequencies() const;

    /// Forgets all samples and zeroes the bars.
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lyric::visual
