#pragma once

#include <string>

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
class MpvPlayer {
public:
    MpvPlayer();
    ~MpvPlayer();

    MpvPlayer(const MpvPlayer&) = delete;
    MpvPlayer& operator=(const MpvPlayer&) = delete;

    /// Creates the underlying mpv instance and attaches it to render into
    /// the native window identified by `windowHandle` (an HWND on
    /// Windows, passed as void* to keep this header platform-neutral).
    /// Must be called exactly once, before any other method. Returns
    /// false on failure.
    bool initialize(void* windowHandle);

    /// Queues a file for playback, replacing whatever was playing.
    /// Returns false if mpv rejects the command outright - the file
    /// itself may still fail to open asynchronously, so check position()/
    /// duration() after a few processEvents() calls to confirm playback
    /// actually started.
    bool loadFile(const std::string& path);

    void play();
    void pause();
    void togglePause();

    /// Seeks to an absolute position (seconds) if `relative` is false, or
    /// forward/backward by `seconds` if `relative` is true.
    void seek(double seconds, bool relative = true);

    /// 0-100, where 100 is the file's original volume.
    void setVolume(double volumePercent);

    double position() const; // seconds into the current file
    double duration() const; // total seconds, or 0 if unknown
    bool isPaused() const;

    /// Which hardware decoder mpv actually ended up using (e.g.
    /// "d3d11va"), or an empty string if decoding in software. Useful for
    /// confirming hardware acceleration is genuinely active.
    std::string hwdecCurrent() const;

    /// Must be called periodically (e.g. once per frame/timer tick, or in
    /// a message loop) so mpv can process its internal event queue. Not
    /// optional - mpv's documentation requires this even if the caller
    /// doesn't care about any specific event.
    void processEvents();

private:
    struct Impl;
    Impl* impl_;
};

} // namespace lyric::video
