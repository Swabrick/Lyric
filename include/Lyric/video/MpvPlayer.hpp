#pragma once

#include "Lyric/video/IVideoBackend.hpp"

#include <string>
#include <utility>
#include <vector>

namespace lyric::video {

/// A thin C++ wrapper around libmpv for hardware-accelerated video
/// playback (Module 3). Hands decode to the GPU via mpv's own internal
/// pipeline ("hwdec=auto" + its default "gpu" video output), which keeps
/// decoded frames entirely in GPU memory - never copied back to system
/// RAM - satisfying the handout's zero-copy requirement. Subtitle
/// rendering (SSA/ASS via libass, including embedded font extraction from
/// .mkv containers) is handled automatically by mpv internally - nothing
/// extra required on our side for that.
///
/// Embeds by attaching to an existing native window handle (an HWND on
/// Windows) rather than participating directly in Qt Quick's scene graph.
/// This is a deliberately simpler, more robust integration pattern than
/// true OpenGL/Vulkan texture sharing inside the UI framework - used by
/// many real-world Qt+mpv players - at the cost of the video surface
/// being a separate native child window rather than a Qt Quick item that
/// can have shader effects applied to it.
class MpvPlayer : public IVideoBackend {
public:
    MpvPlayer();
    ~MpvPlayer() override;
    MpvPlayer(const MpvPlayer&) = delete;
    MpvPlayer& operator=(const MpvPlayer&) = delete;

    /// An mpv option (e.g. "vo" = "null") to apply in initialize(), before
    /// mpv starts. Used by tests to run without a screen or sound device.
    void setInitOption(const std::string& name, const std::string& value);

    bool initialize(void* windowHandle) override;
    bool loadFile(const std::string& path) override;
    bool loadStreams(const std::string& video, const std::string& audio, const std::string& userAgent) override;
    void stop() override;
    void play() override;
    void pause() override;
    void togglePause() override;
    void seek(double seconds, bool relative = true) override;
    void setVolume(double volumePercent) override;

    double position() const override;
    double duration() const override;
    bool isPaused() const override;
    std::string hwdecCurrent() const override;

    std::vector<VideoTrack> tracks() const override;
    void setAudioTrack(int id) override;
    void setSubtitleTrack(int id) override;
    int audioTrack() const override;
    int subtitleTrack() const override;
    double subtitleDelay() const override;
    void setSubtitleDelay(double seconds) override;
    VideoInfo videoInfo() const override;

    bool endOfFile() const override;
    std::string lastError() const override;
    void processEvents() override;

private:
    struct Impl;
    Impl* impl_;
    std::vector<std::pair<std::string, std::string>> initOptions_;
};

} // namespace lyric::video
