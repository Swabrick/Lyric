#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace lyric::ui {

/// What the operating system's media UI should show about what is playing.
struct MediaState {
    bool hasTrack = false;
    bool playing = false;
    std::string title;
    std::string artist;
    std::string album;
    std::string artFile;                 ///< Absolute path of a cover image, or empty.
    std::string trackId;                 ///< Anything that changes with the track (a path, a serial).
    std::int64_t durationUs = 0;
    bool canNext = false;
    bool canPrevious = false;
    double volume = 1.0;                 ///< 0..1

    bool sameAs(const MediaState& o) const {
        return hasTrack == o.hasTrack && playing == o.playing && title == o.title && artist == o.artist &&
               album == o.album && artFile == o.artFile && trackId == o.trackId && durationUs == o.durationUs &&
               canNext == o.canNext && canPrevious == o.canPrevious && volume == o.volume;
    }
};

/// A request from outside the app (a media key, a headset button, a desktop widget).
enum class MediaCommandKind { Play, Pause, PlayPause, Stop, Next, Previous, SeekTo, SeekBy, SetVolume };

struct MediaCommand {
    MediaCommandKind kind = MediaCommandKind::PlayPause;
    std::int64_t microseconds = 0;       ///< SeekTo (absolute) / SeekBy (relative)
    double value = 0.0;                  ///< SetVolume, 0..1
};

/// One way of talking to the OS about media: MPRIS on Linux, media keys on
/// Windows. Qt-free interface; the Qt-side glue (OsMediaIntegration) owns one.
class IOsMediaBackend {
public:
    using CommandHandler = std::function<void(const MediaCommand&)>;
    using PositionProvider = std::function<std::int64_t()>;  ///< microseconds into the track

    virtual ~IOsMediaBackend() = default;

    /// Short, user-visible: "MPRIS", "Media keys", ...
    virtual std::string name() const = 0;
    /// False if the backend could not start (e.g. another program owns the media keys).
    virtual bool active() const = 0;
    /// One sentence for Settings: what works, and what does not.
    virtual std::string description() const = 0;

    /// The handler may be called from any thread.
    virtual void setCommandHandler(CommandHandler handler) = 0;
    virtual void setPositionProvider(PositionProvider provider) = 0;
    /// Called from the GUI thread whenever anything in `state` changed.
    virtual void update(const MediaState& state) = 0;
};

/// The backend for this platform, or null if there is none.
std::unique_ptr<IOsMediaBackend> createPlatformMediaBackend();

#ifdef _WIN32
/// Windows: the media keys (play/pause, next, previous, stop) through hot keys on
/// a hidden message window. Qt-free.
std::unique_ptr<IOsMediaBackend> createWindowsMediaKeysBackend();
#endif

} // namespace lyric::ui
