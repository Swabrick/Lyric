#pragma once

#include <optional>
#include <string>

namespace lyric::series {

/// Technical facts about a media file, read from its container headers
/// (fast - nothing is decoded).
struct MediaInfo {
    bool hasVideo = false;
    std::string videoCodec;     ///< e.g. "h264", "hevc", "av1"
    int width = 0;
    int height = 0;
    double frameRate = 0.0;     ///< Frames per second, 0 if unknown.

    bool hasAudio = false;
    std::string audioCodec;     ///< e.g. "aac", "opus", "eac3"
    int audioChannels = 0;
    int audioSampleRate = 0;

    double durationSeconds = 0.0;
};

/// Opens `path` with FFmpeg's libavformat and reports its first real
/// video stream (embedded cover art is skipped) and its default - or
/// first - audio stream.
///
/// Returns std::nullopt if the file can't be opened or isn't recognised
/// as media. The FFmpeg headers stay hidden in the .cpp file.
std::optional<MediaInfo> probeMedia(const std::string& path);

} // namespace lyric::series
