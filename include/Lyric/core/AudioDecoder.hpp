#pragma once

#include <functional>
#include <string>

namespace lyric::core {

/// Decodes an audio file (anything FFmpeg's demuxers/decoders support -
/// MP3, FLAC, WAV, OGG, etc.) into interleaved 32-bit float PCM.
///
/// This wraps libavformat (demuxing), libavcodec (decoding), and
/// libswresample (converting the decoder's native sample format into
/// interleaved float32, whatever that native format was).
///
/// Uses the pimpl idiom deliberately: every consumer of this header (main.cpp,
/// the UI, tests) would otherwise have to see raw FFmpeg C headers, which are
/// large, C-style, and easy to misuse. Only AudioDecoder.cpp includes them.
class AudioDecoder {
public:
    /// Filled in by decode() once the file is successfully opened.
    struct StreamInfo {
        int sampleRate = 0;
        int channelCount = 0;
        double durationSeconds = 0.0;
    };

    /// Called for each block of decoded, interleaved float32 samples as
    /// they become available. `sampleCount` is the number of samples PER
    /// CHANNEL in this block (the buffer holds sampleCount * channelCount
    /// floats total, interleaved).
    using SampleCallback = std::function<void(const float* interleaved, int sampleCount)>;

    AudioDecoder();
    ~AudioDecoder();

    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;

    /// Opens `path`, decodes the whole file synchronously on the calling
    /// thread, and invokes `onSamples` for each decoded block as it's
    /// produced. Returns false (and logs a reason to stderr) on failure.
    ///
    /// IMPORTANT: this call blocks until the entire file has been decoded.
    /// Always run it on a dedicated decode thread - never on the audio
    /// callback thread or the UI thread.
    bool decode(const std::string& path,
                StreamInfo& outInfo,
                const SampleCallback& onSamples);

private:
    struct Impl;
    Impl* impl_;
};

} // namespace lyric::core
