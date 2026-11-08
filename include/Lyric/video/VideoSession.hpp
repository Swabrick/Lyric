#pragma once

#include "Lyric/video/IVideoBackend.hpp"
#include "Lyric/video/PlaybackStateStore.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lyric::video {

/// The logic of watching one video, around an IVideoBackend:
///
///  * open(): loads the file and, if it was watched before, resumes where it
///    stopped with the same audio track, subtitle track and subtitle delay;
///  * tick(): called a few times a second - keeps the saved state fresh (every
///    few seconds and when something changes), so a crash loses very little;
///  * end of file: forgets the saved position (so the next play starts over)
///    and reports it, so the caller can go on to the next episode;
///  * "almost finished" files (the credits) are not resumed.
///
/// Qt-free: the UI's VideoController is a thin wrapper, and tests drive it
/// with a fake backend and a fake clock.
class VideoSession {
public:
    struct Options {
        double minResumeSeconds = 10.0;    ///< Earlier than this, start from the beginning.
        double finishedTailSeconds = 30.0; ///< Within this of the end counts as finished.
        double saveIntervalSeconds = 3.0;
        double trackApplyDelaySeconds = 0.0;
    };

    /// `store` may be null (nothing is remembered).
    VideoSession(IVideoBackend& backend, PlaybackStateStore* store);
    VideoSession(IVideoBackend& backend, PlaybackStateStore* store, Options options);
    ~VideoSession();
    VideoSession(const VideoSession&) = delete;
    VideoSession& operator=(const VideoSession&) = delete;

    /// Loads `path`. Returns false if the backend refused it.
    bool open(const std::string& path, std::int64_t nowMs);
    /// Like open(), for a video that is played from separate picture and sound streams (see
    /// IVideoBackend::loadStreams). `path` is still the video's own address (what resume remembers it by).
    bool openStreams(const std::string& path, const std::string& video, const std::string& audio,
                     const std::string& userAgent, std::int64_t nowMs);
    /// Saves the state and unloads.
    void close();

    /// Drives resume and saving. Returns true exactly once when the file has
    /// just played to its end.
    bool tick(std::int64_t nowMs);

    /// Writes the state right now (also done by close() and on changes).
    void saveNow();

    bool active() const { return !path_.empty(); }
    const std::string& path() const { return path_; }
    /// The position the file was resumed from (0 if it started from the beginning).
    double resumedFrom() const { return resumedFrom_; }

    // Changes that must be remembered with the file.
    void selectAudio(int trackId);
    void selectSubtitle(int trackId);
    void adjustSubtitleDelay(double deltaSeconds);
    void setSubtitleDelay(double seconds);

    /// True if the saved state says `path` is worth resuming, and where.
    static std::optional<double> resumePointFor(const PlaybackState& state, const Options& options);

private:
    bool begin(const std::string& path, std::int64_t nowMs, const std::function<bool()>& load);
    void applySavedState(std::int64_t nowMs);
    bool shouldResume(const PlaybackState& state) const;

    IVideoBackend& backend_;
    PlaybackStateStore* store_;
    Options options_;

    std::string path_;
    bool pendingResume_ = false;
    std::optional<PlaybackState> saved_;
    double resumedFrom_ = 0.0;
    std::int64_t lastSaveMs_ = 0;
    std::int64_t openedMs_ = 0;
    double lastPosition_ = 0.0;
    double lastDuration_ = 0.0;
    int audioWanted_ = -1;
    int subtitleWanted_ = -1;
    double delayWanted_ = 0.0;
    bool finished_ = false;
    bool tracksApplied_ = false;
};

} // namespace lyric::video
