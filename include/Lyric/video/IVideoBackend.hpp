#pragma once

#include <string>
#include <vector>

namespace lyric::video {

/// One audio / subtitle / video stream of the loaded file.
struct VideoTrack {
    int id = 0;               ///< The backend's id for this track (what setAudioTrack() takes).
    std::string type;         ///< "audio", "sub" or "video".
    std::string title;
    std::string language;     ///< e.g. "eng", "jpn".
    std::string codec;
    bool selected = false;
    bool isDefault = false;
    bool external = false;
};

/// What the picture looks like, for the badges in the overlay.
struct VideoInfo {
    int width = 0;
    int height = 0;
    double fps = 0.0;
    bool hdr = false;         ///< PQ or HLG transfer.
    std::string codec;
};

/// Everything the video screen needs from a player, so the logic around it
/// (resume, overlay, playlists) can be tested with a fake and the real
/// libmpv wrapper stays a thin layer.
class IVideoBackend {
public:
    virtual ~IVideoBackend() = default;

    /// `windowHandle` is the native window the picture is drawn into.
    virtual bool initialize(void* windowHandle) = 0;
    virtual bool loadFile(const std::string& path) = 0;
    /// Loads a video whose picture and sound are two separate streams (how YouTube serves 1080p): `video` is
    /// played and `audio` is added as its sound; `userAgent` is what the server expects (empty: the default).
    /// The default plays `video` alone, which is right for a stream that carries both.
    virtual bool loadStreams(const std::string& video, const std::string& audio, const std::string& userAgent) {
        (void)audio;
        (void)userAgent;
        return loadFile(video);
    }
    virtual void stop() = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void togglePause() = 0;
    virtual void seek(double seconds, bool relative = true) = 0;
    virtual void setVolume(double volumePercent) = 0;

    virtual double position() const = 0;
    virtual double duration() const = 0;
    virtual bool isPaused() const = 0;
    virtual std::string hwdecCurrent() const = 0;

    virtual std::vector<VideoTrack> tracks() const = 0;
    /// Selects an audio track; a negative id means "automatic".
    virtual void setAudioTrack(int id) = 0;
    /// Selects a subtitle track; a negative id (or 0) turns subtitles off.
    virtual void setSubtitleTrack(int id) = 0;
    virtual int audioTrack() const = 0;
    virtual int subtitleTrack() const = 0;  ///< 0 when off.
    virtual double subtitleDelay() const = 0;
    virtual void setSubtitleDelay(double seconds) = 0;
    virtual VideoInfo videoInfo() const = 0;

    /// True once the loaded file has played to its end (cleared by loadFile()).
    virtual bool endOfFile() const = 0;
    /// A message for the last load/playback failure, empty if none.
    virtual std::string lastError() const = 0;

    /// Pumps the backend's event queue; call a few times a second.
    virtual void processEvents() = 0;
};

} // namespace lyric::video
