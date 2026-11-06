#pragma once

#include "Lyric/core/IInputStream.hpp"
#include "Lyric/core/InputStreamRegistry.hpp"

#include <functional>
#include <memory>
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

    /// Where "scheme://..." addresses are opened (e.g. "yt://" for a streamed song). Set once at
    /// start-up; the registry must outlive every decode. Plain paths and "file://" never need it.
    static void setStreamRegistry(const InputStreamRegistry* registry);

    /// True if `path` is an address opened through the stream registry rather than a local file.
    static bool isRemote(const std::string& path);

    AudioDecoder();
    ~AudioDecoder();

    /// The format the samples are delivered in. 0 keeps the file's own value. The engine asks for its own
    /// rate and channel count, so every track reaches the mixer in one format whatever the file is:
    /// 44.1 kHz and 48 kHz songs both play at the right speed, a mono song comes out on both channels and a
    /// surround song is folded down to stereo. `StreamInfo` then reports the delivered format.
    void setOutputFormat(int sampleRate, int channelCount);  // defined in the .cpp, where Impl is a complete type

    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;

    /// Opens `path`, decodes the whole file synchronously on the calling
    /// thread, and invokes `onSamples` for each decoded block as it's
    /// produced. Returns false (and logs a reason to stderr) on genuine
    /// failure to open/decode; returns true if decoding completed OR was
    /// stopped early via `shouldContinue` (that's treated as an
    /// intentional stop, not an error).
    ///
    /// `shouldContinue` is checked once per packet read - return false
    /// from it to stop decoding early (e.g. the user hit "skip", or a
    /// caller is just probing a file's format and doesn't need the whole
    /// thing). Defaults to always-true, i.e. decode the entire file.
    ///
    /// IMPORTANT: this call blocks until decoding finishes or is stopped.
    /// Always run it on a dedicated decode thread - never on the audio
    /// callback thread or the UI thread.
    ///
    /// `startSeconds` begins decoding at that position instead of the start
    /// of the file: the demuxer seeks near it and the few samples before the
    /// exact point are dropped, so the first sample delivered is the one at
    /// `startSeconds` (to within a sample). If the container can't seek, the
    /// decoder falls back to decoding from the start and discarding.
    bool decode(const std::string& path,
                StreamInfo& outInfo,
                const SampleCallback& onSamples,
                const std::function<bool()>& shouldContinue = [] { return true; },
                double startSeconds = 0.0);

    /// Same as above, but reads the bytes from any IInputStream instead of
    /// a file path - a local file, a memory buffer, or (in future) an HLS
    /// download or torrent. The caller keeps ownership and must keep the
    /// stream alive until this call returns. The path-based overload is a
    /// thin wrapper around this one, so every decode goes through the
    /// same stream abstraction.
    bool decode(IInputStream& stream,
                StreamInfo& outInfo,
                const SampleCallback& onSamples,
                const std::function<bool()>& shouldContinue = [] { return true; },
                double startSeconds = 0.0);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lyric::core
