#include "Lyric/video/VideoSession.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::video {

VideoSession::VideoSession(IVideoBackend& backend, PlaybackStateStore* store)
    : VideoSession(backend, store, Options{}) {}

VideoSession::VideoSession(IVideoBackend& backend, PlaybackStateStore* store, Options options)
    : backend_(backend), store_(store), options_(options) {}

VideoSession::~VideoSession() {
    if (active()) {
        saveNow();
    }
}

std::optional<double> VideoSession::resumePointFor(const PlaybackState& state, const Options& options) {
    if (state.positionSeconds < options.minResumeSeconds) {
        return std::nullopt;
    }
    if (state.durationSeconds > 0.0 && state.positionSeconds > state.durationSeconds - options.finishedTailSeconds) {
        return std::nullopt;
    }
    return state.positionSeconds;
}

bool VideoSession::shouldResume(const PlaybackState& state) const {
    return resumePointFor(state, options_).has_value();
}

bool VideoSession::open(const std::string& path, std::int64_t nowMs) {
    return begin(path, nowMs, [&] { return backend_.loadFile(path); });
}

bool VideoSession::openStreams(const std::string& path, const std::string& video, const std::string& audio,
                               const std::string& userAgent, std::int64_t nowMs) {
    return begin(path, nowMs, [&] { return backend_.loadStreams(video, audio, userAgent); });
}

bool VideoSession::begin(const std::string& path, std::int64_t nowMs, const std::function<bool()>& load) {
    if (active()) {
        saveNow();
    }
    path_.clear();
    saved_.reset();
    resumedFrom_ = 0.0;
    lastPosition_ = 0.0;
    lastDuration_ = 0.0;
    audioWanted_ = -1;
    subtitleWanted_ = -1;
    delayWanted_ = 0.0;
    finished_ = false;
    tracksApplied_ = false;

    if (!load()) {
        return false;
    }
    path_ = path;
    openedMs_ = nowMs;
    lastSaveMs_ = nowMs;
    pendingResume_ = false;
    if (store_) {
        saved_ = store_->load(path);
        if (saved_) {
            audioWanted_ = saved_->audioTrackId;
            subtitleWanted_ = saved_->subtitleTrackId;
            delayWanted_ = saved_->subtitleDelaySeconds;
            pendingResume_ = shouldResume(*saved_);
        }
    }
    return true;
}

void VideoSession::close() {
    if (!active()) {
        return;
    }
    saveNow();
    backend_.stop();
    path_.clear();
}

void VideoSession::applySavedState(std::int64_t nowMs) {
    (void)nowMs;
    // The file is loaded enough to report a length: now seeking, track choice and delay take effect.
    if (pendingResume_ && saved_) {
        backend_.seek(saved_->positionSeconds, /*relative=*/false);
        resumedFrom_ = saved_->positionSeconds;
        lastPosition_ = saved_->positionSeconds;
    }
    pendingResume_ = false;
    if (saved_) {
        if (audioWanted_ >= 0) {
            backend_.setAudioTrack(audioWanted_);
        }
        if (subtitleWanted_ >= 0) {
            backend_.setSubtitleTrack(subtitleWanted_);
        }
        backend_.setSubtitleDelay(delayWanted_);
    }
    tracksApplied_ = true;
}

bool VideoSession::tick(std::int64_t nowMs) {
    if (!active()) {
        return false;
    }
    backend_.processEvents();

    const double duration = backend_.duration();
    if (!tracksApplied_ && duration > 0.0) {
        applySavedState(nowMs);
    }

    if (backend_.endOfFile() && !finished_) {
        finished_ = true;
        if (store_) {
            store_->erase(path_);  // watched to the end: next time it starts over
        }
        saved_.reset();
        path_.clear();
        return true;
    }

    const double position = backend_.position();
    // After the file ends the backend reports 0; keep the last real position.
    if (position > 0.0 || lastPosition_ == 0.0) {
        lastPosition_ = position > 0.0 ? position : lastPosition_;
    }
    if (duration > 0.0) {
        lastDuration_ = duration;
    }
    if (tracksApplied_ && nowMs - lastSaveMs_ >= static_cast<std::int64_t>(options_.saveIntervalSeconds * 1000.0)) {
        saveNow();
        lastSaveMs_ = nowMs;
    }
    return false;
}

void VideoSession::saveNow() {
    if (!store_ || !active() || !tracksApplied_) {
        return;  // nothing meaningful yet: don't overwrite a good saved position with 0
    }
    // Use the live position (a seek may have happened since the last tick); at the very end it reads 0, so keep the last good one.
    const double live = backend_.position();
    if (live > 0.0) {
        lastPosition_ = live;
    }
    PlaybackState state;
    state.path = path_;
    state.positionSeconds = lastPosition_;
    state.durationSeconds = lastDuration_;
    state.audioTrackId = backend_.audioTrack() > 0 ? backend_.audioTrack() : audioWanted_;
    state.subtitleTrackId = backend_.subtitleTrack();
    state.subtitleDelaySeconds = backend_.subtitleDelay();
    store_->save(state);
}

void VideoSession::selectAudio(int trackId) {
    audioWanted_ = trackId;
    backend_.setAudioTrack(trackId);
    saveNow();
}

void VideoSession::selectSubtitle(int trackId) {
    subtitleWanted_ = trackId;
    backend_.setSubtitleTrack(trackId);
    saveNow();
}

void VideoSession::adjustSubtitleDelay(double deltaSeconds) {
    setSubtitleDelay(backend_.subtitleDelay() + deltaSeconds);
}

void VideoSession::setSubtitleDelay(double seconds) {
    const double clamped = std::clamp(std::round(seconds * 20.0) / 20.0, -60.0, 60.0);  // 50 ms steps
    delayWanted_ = clamped;
    backend_.setSubtitleDelay(clamped);
    saveNow();
}

} // namespace lyric::video
