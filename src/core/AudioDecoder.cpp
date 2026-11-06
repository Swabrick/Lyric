#include "Lyric/core/AudioDecoder.hpp"

#include "Lyric/core/InputStreams.hpp"
#include "Lyric/core/PathUtil.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace lyric::core {

namespace {

constexpr int kIoBufferSize = 32 * 1024;

// FFmpeg calls these two functions to pull bytes from our IInputStream.
// `opaque` is the IInputStream* we handed to avio_alloc_context().
int readPacket(void* opaque, std::uint8_t* buffer, int size) {
    auto* stream = static_cast<IInputStream*>(opaque);
    const std::size_t got = stream->read(buffer, static_cast<std::size_t>(size));
    return got == 0 ? AVERROR_EOF : static_cast<int>(got);
}

std::int64_t seekPacket(void* opaque, std::int64_t offset, int whence) {
    auto* stream = static_cast<IInputStream*>(opaque);

    // FFmpeg asks "how big are you?" with this special flag instead of a seek.
    if (whence & AVSEEK_SIZE) {
        return stream->getLength();  // -1 means unknown, which FFmpeg understands
    }

    SeekOrigin origin = SeekOrigin::Begin;
    switch (whence & ~AVSEEK_FORCE) {
        case SEEK_SET: origin = SeekOrigin::Begin; break;
        case SEEK_CUR: origin = SeekOrigin::Current; break;
        case SEEK_END: origin = SeekOrigin::End; break;
        default: return -1;
    }
    return stream->seek(offset, origin) ? stream->tell() : -1;
}

} // namespace

struct AudioDecoder::Impl {
    AVFormatContext* formatCtx = nullptr;
    AVCodecContext* codecCtx = nullptr;
    SwrContext* swrCtx = nullptr;
    AVIOContext* ioCtx = nullptr;  // our custom reader; FFmpeg does NOT free it for us
    int streamIndex = -1;
    int outputRate = 0;      // 0 = the file's own
    int outputChannels = 0;  // 0 = the file's own
    bool networkStream = false;    // opened through a stream address: probe lightly, every byte costs time

    void cleanup() {
        if (swrCtx) {
            swr_free(&swrCtx);
        }
        if (codecCtx) {
            avcodec_free_context(&codecCtx);
        }
        if (formatCtx) {
            avformat_close_input(&formatCtx);
        }
        if (ioCtx) {
            av_freep(&ioCtx->buffer);  // FFmpeg may have swapped the buffer, so free ITS pointer
            avio_context_free(&ioCtx);
        }
        streamIndex = -1;
    }
};

void AudioDecoder::setOutputFormat(int sampleRate, int channelCount) {
    impl_->outputRate = sampleRate > 0 ? sampleRate : 0;
    impl_->outputChannels = channelCount > 0 ? channelCount : 0;
}

AudioDecoder::AudioDecoder() : impl_(std::make_unique<Impl>()) {}

AudioDecoder::~AudioDecoder() {
    impl_->cleanup();
}

namespace {
std::atomic<const InputStreamRegistry*> g_streamRegistry{nullptr};
}

void AudioDecoder::setStreamRegistry(const InputStreamRegistry* registry) {
    g_streamRegistry.store(registry);
}

bool AudioDecoder::isRemote(const std::string& path) {
    const std::string scheme = InputStreamRegistry::schemeOf(path);
    return !scheme.empty() && scheme != "file";
}

bool AudioDecoder::decode(const std::string& path,
                           StreamInfo& outInfo,
                           const SampleCallback& onSamples,
                           const std::function<bool()>& shouldContinue,
                           double startSeconds) {
    std::unique_ptr<IInputStream> stream;
    if (isRemote(path)) {
        const InputStreamRegistry* registry = g_streamRegistry.load();
        stream = registry ? registry->open(path) : nullptr;
    } else {
        stream = FileInputStream::open(pathFromUtf8(path));
    }
    if (!stream) {
        std::cerr << "AudioDecoder: could not open '" << path << "'\n";
        return false;
    }
    impl_->networkStream = isRemote(path);
    return decode(*stream, outInfo, onSamples, shouldContinue, startSeconds);
}

bool AudioDecoder::decode(IInputStream& input,
                           StreamInfo& outInfo,
                           const SampleCallback& onSamples,
                           const std::function<bool()>& shouldContinue,
                           double startSeconds) {
    Impl& impl = *impl_;
    impl.cleanup();  // safe if this decoder object is reused
    const bool networkStream = impl.networkStream;
    impl.networkStream = false;
    const std::string path = input.name();  // only used in log messages below

    // Wire FFmpeg's I/O to our stream instead of letting it open a file.
    auto* ioBuffer = static_cast<std::uint8_t*>(av_malloc(kIoBufferSize));
    if (ioBuffer == nullptr) {
        std::cerr << "AudioDecoder: out of memory\n";
        return false;
    }
    impl.ioCtx = avio_alloc_context(ioBuffer, kIoBufferSize, 0, &input, readPacket, nullptr,
                                    input.isSeekable() ? seekPacket : nullptr);
    if (impl.ioCtx == nullptr) {
        av_free(ioBuffer);
        std::cerr << "AudioDecoder: failed to allocate I/O context\n";
        return false;
    }

    impl.formatCtx = avformat_alloc_context();
    if (impl.formatCtx == nullptr) {
        impl.cleanup();
        return false;
    }
    impl.formatCtx->pb = impl.ioCtx;

    // The name is passed only as a hint (its extension helps format
    // detection); no file is opened by FFmpeg since `pb` is already set.
    if (avformat_open_input(&impl.formatCtx, path.c_str(), nullptr, nullptr) != 0) {
        std::cerr << "AudioDecoder: could not open '" << path << "'\n";
        impl.cleanup();
        return false;
    }

    // A song fetched over the network: the container header is in the first few tens of kilobytes, so do
    // not let FFmpeg read megabytes (the default) before it lets the song start.
    if (networkStream) {
        impl.formatCtx->probesize = 192 * 1024;
        impl.formatCtx->max_analyze_duration = 1'000'000;  // 1 s
    }
    const int infoResult = avformat_find_stream_info(impl.formatCtx, nullptr);
    if (infoResult < 0) {
        std::cerr << "AudioDecoder: could not find stream info in '" << path << "'\n";
        impl.cleanup();
        return false;
    }

    const AVCodec* decoder = nullptr;
    int streamIndex = av_find_best_stream(impl.formatCtx, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (streamIndex < 0 || decoder == nullptr) {
        std::cerr << "AudioDecoder: no audio stream found in '" << path << "'\n";
        impl.cleanup();
        return false;
    }
    impl.streamIndex = streamIndex;

    impl.codecCtx = avcodec_alloc_context3(decoder);
    if (!impl.codecCtx) {
        std::cerr << "AudioDecoder: failed to allocate codec context\n";
        impl.cleanup();
        return false;
    }

    AVStream* stream = impl.formatCtx->streams[streamIndex];
    if (avcodec_parameters_to_context(impl.codecCtx, stream->codecpar) < 0) {
        std::cerr << "AudioDecoder: failed to copy codec parameters\n";
        impl.cleanup();
        return false;
    }

    if (avcodec_open2(impl.codecCtx, decoder, nullptr) < 0) {
        std::cerr << "AudioDecoder: failed to open codec\n";
        impl.cleanup();
        return false;
    }

    // Output format: interleaved float32 at the requested sample rate and channel count (or the file's own
    // when none was asked for). libswresample converts the rate and mixes the channels (mono to stereo,
    // surround down to stereo) so the engine always gets what it expects.
    const int sourceRate = impl.codecCtx->sample_rate;
    const int outRate = impl.outputRate > 0 ? impl.outputRate : sourceRate;
    AVChannelLayout outLayout{};
    if (impl.outputChannels > 0 && impl.outputChannels != impl.codecCtx->ch_layout.nb_channels) {
        av_channel_layout_default(&outLayout, impl.outputChannels);
    } else {
        av_channel_layout_copy(&outLayout, &impl.codecCtx->ch_layout);
    }
    int ret = swr_alloc_set_opts2(
        &impl.swrCtx,
        &outLayout, AV_SAMPLE_FMT_FLT, outRate,
        &impl.codecCtx->ch_layout, impl.codecCtx->sample_fmt, sourceRate,
        0, nullptr);
    const int outChannels = outLayout.nb_channels;
    av_channel_layout_uninit(&outLayout);

    if (ret < 0 || !impl.swrCtx || swr_init(impl.swrCtx) < 0) {
        std::cerr << "AudioDecoder: failed to set up resampler\n";
        impl.cleanup();
        return false;
    }

    outInfo.sampleRate = outRate;
    outInfo.channelCount = outChannels;
    outInfo.durationSeconds = (stream->duration > 0 && stream->time_base.den > 0)
        ? stream->duration * av_q2d(stream->time_base)
        : (impl.formatCtx->duration > 0
               ? impl.formatCtx->duration / static_cast<double>(AV_TIME_BASE)
               : 0.0);

    // --- Optional start position -------------------------------------
    // `nextPositionSeconds` is where the NEXT decoded sample sits in the
    // track. After a successful seek the first frame's timestamp tells us
    // where the demuxer really landed (it lands on or before the target);
    // everything before `seekTarget` is then dropped.
    const double seekTarget = std::max(0.0, startSeconds);
    double nextPositionSeconds = 0.0;
    bool awaitingFirstFrameAfterSeek = false;
    if (seekTarget > 0.0) {
        const std::int64_t ts = static_cast<std::int64_t>(seekTarget * AV_TIME_BASE);
        if (av_seek_frame(impl.formatCtx, -1, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
            avcodec_flush_buffers(impl.codecCtx);
            awaitingFirstFrameAfterSeek = true;
        }
        // If the seek failed we simply decode from the start and discard.
    }
    const double streamStartSeconds =
        (stream->start_time != AV_NOPTS_VALUE) ? stream->start_time * av_q2d(stream->time_base) : 0.0;

    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    std::vector<float> outputBuffer;

    while (shouldContinue() && av_read_frame(impl.formatCtx, packet) >= 0) {
        if (packet->stream_index == impl.streamIndex) {
            if (avcodec_send_packet(impl.codecCtx, packet) == 0) {
                while (avcodec_receive_frame(impl.codecCtx, frame) == 0) {
                    int maxOutSamples = swr_get_out_samples(impl.swrCtx, frame->nb_samples);
                    outputBuffer.resize(static_cast<std::size_t>(maxOutSamples) * outInfo.channelCount);

                    uint8_t* outPtr = reinterpret_cast<uint8_t*>(outputBuffer.data());
                    int convertedSamples = swr_convert(
                        impl.swrCtx, &outPtr, maxOutSamples,
                        const_cast<const uint8_t**>(frame->data), frame->nb_samples);

                    if (awaitingFirstFrameAfterSeek) {
                        awaitingFirstFrameAfterSeek = false;
                        nextPositionSeconds = (frame->best_effort_timestamp != AV_NOPTS_VALUE)
                            ? frame->best_effort_timestamp * av_q2d(stream->time_base) - streamStartSeconds
                            : seekTarget;
                    }

                    // Drop the samples that lie before the requested start.
                    int skip = 0;
                    if (nextPositionSeconds < seekTarget) {
                        skip = static_cast<int>(std::lround((seekTarget - nextPositionSeconds) * outInfo.sampleRate));
                        skip = std::min(skip, std::max(convertedSamples, 0));
                    }
                    nextPositionSeconds += static_cast<double>(frame->nb_samples) / sourceRate;  // the frame's length in the file's own rate

                    if (convertedSamples > skip && onSamples) {
                        onSamples(outputBuffer.data() + static_cast<std::size_t>(skip) * outInfo.channelCount,
                                  convertedSamples - skip);
                    }
                }
            }
        }
        av_packet_unref(packet);
    }

    // Only flush the resampler's trailing samples if we reached the real
    // end of the file - if shouldContinue() is what stopped us, there's
    // no "end" to flush, we just stopped early on purpose.
    if (shouldContinue()) {
        int flushSamples = swr_get_out_samples(impl.swrCtx, 0);
        if (flushSamples > 0) {
            outputBuffer.resize(static_cast<std::size_t>(flushSamples) * outInfo.channelCount);
            uint8_t* outPtr = reinterpret_cast<uint8_t*>(outputBuffer.data());
            int converted = swr_convert(impl.swrCtx, &outPtr, flushSamples, nullptr, 0);
            if (converted > 0 && onSamples) {
                onSamples(outputBuffer.data(), converted);
            }
        }
    }

    av_frame_free(&frame);
    av_packet_free(&packet);
    impl.cleanup();

    return true;
}

} // namespace lyric::core
