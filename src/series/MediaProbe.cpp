#include "Lyric/series/MediaProbe.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/rational.h>
}

#include <memory>

namespace lyric::series {

namespace {

// RAII wrapper so the format context is ALWAYS closed, on every return path.
struct FormatContextCloser {
    void operator()(AVFormatContext* context) const {
        avformat_close_input(&context);
    }
};
using FormatContextPtr = std::unique_ptr<AVFormatContext, FormatContextCloser>;

double frameRateOf(const AVStream& stream) {
    AVRational rate = stream.avg_frame_rate;
    if (rate.num <= 0 || rate.den <= 0) {
        rate = stream.r_frame_rate;
    }
    return (rate.num > 0 && rate.den > 0) ? av_q2d(rate) : 0.0;
}

} // namespace

std::optional<MediaInfo> probeMedia(const std::string& path) {
    AVFormatContext* raw = nullptr;
    if (avformat_open_input(&raw, path.c_str(), nullptr, nullptr) != 0) {
        return std::nullopt;  // avformat_open_input frees `raw` itself on failure
    }
    FormatContextPtr context(raw);

    if (avformat_find_stream_info(context.get(), nullptr) < 0) {
        return std::nullopt;
    }

    MediaInfo info;
    if (context->duration != AV_NOPTS_VALUE) {
        info.durationSeconds = static_cast<double>(context->duration) / AV_TIME_BASE;
    }

    const AVStream* audioStream = nullptr;

    for (unsigned int i = 0; i < context->nb_streams; ++i) {
        const AVStream* stream = context->streams[i];
        const AVCodecParameters* codec = stream->codecpar;

        if (codec->codec_type == AVMEDIA_TYPE_VIDEO) {
            // Cover art ("attached pic") shows up as a video stream in
            // mkv/mp3 files - it is not the real picture.
            if (info.hasVideo || (stream->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
                continue;
            }
            info.hasVideo = true;
            info.videoCodec = avcodec_get_name(codec->codec_id);
            info.width = codec->width;
            info.height = codec->height;
            info.frameRate = frameRateOf(*stream);
        } else if (codec->codec_type == AVMEDIA_TYPE_AUDIO) {
            // Prefer the stream flagged "default"; otherwise the first.
            const bool isDefault = (stream->disposition & AV_DISPOSITION_DEFAULT) != 0;
            const bool currentIsDefault =
                audioStream != nullptr && (audioStream->disposition & AV_DISPOSITION_DEFAULT) != 0;
            if (audioStream == nullptr || (isDefault && !currentIsDefault)) {
                audioStream = stream;
            }
        }
    }

    if (audioStream != nullptr) {
        const AVCodecParameters* codec = audioStream->codecpar;
        info.hasAudio = true;
        info.audioCodec = avcodec_get_name(codec->codec_id);
        info.audioChannels = codec->ch_layout.nb_channels;
        info.audioSampleRate = codec->sample_rate;
    }

    if (!info.hasVideo && !info.hasAudio) {
        return std::nullopt;
    }
    return info;
}

} // namespace lyric::series
