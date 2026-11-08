#pragma once

// A scriptable IVideoBackend for tests: nothing is decoded; position advances
// only when the test says so, and every call the code under test makes is recorded.

#include "Lyric/video/IVideoBackend.hpp"

#include <string>
#include <vector>

namespace lyric::testing {

class FakeVideoBackend : public lyric::video::IVideoBackend {
public:
    bool initialize(void*) override { return true; }
    struct StreamLoad { std::string video, audio, userAgent; };
    std::vector<StreamLoad> streamLoads;   // what loadStreams() was given
    bool loadStreams(const std::string& video, const std::string& audio, const std::string& userAgent) override {
        if (refuseLoads) {
            return false;
        }
        streamLoads.push_back({video, audio, userAgent});
        return loadFile(video);
    }
    bool loadFile(const std::string& path) override {
        if (refuseLoads) {
            return false;
        }
        loaded.push_back(path);
        file_ = path;
        position_ = 0.0;
        ended_ = false;
        duration_ = durationOnLoad;
        paused_ = false;
        return true;
    }
    void stop() override { stopped = true; file_.clear(); }
    void play() override { paused_ = false; }
    void pause() override { paused_ = true; }
    void togglePause() override { paused_ = !paused_; }
    void seek(double seconds, bool relative) override {
        seeks.push_back({seconds, relative});
        position_ = relative ? position_ + seconds : seconds;
    }
    void setVolume(double v) override { volume = v; }

    double position() const override { return ended_ ? 0.0 : position_; }
    double duration() const override { return file_.empty() ? 0.0 : duration_; }
    bool isPaused() const override { return paused_; }
    std::string hwdecCurrent() const override { return "d3d11va"; }

    std::vector<lyric::video::VideoTrack> tracks() const override { return trackList; }
    void setAudioTrack(int id) override { audio_ = id; audioCalls.push_back(id); }
    void setSubtitleTrack(int id) override { sub_ = id < 0 ? 0 : id; subCalls.push_back(id); }
    int audioTrack() const override { return audio_; }
    int subtitleTrack() const override { return sub_; }
    double subtitleDelay() const override { return delay_; }
    void setSubtitleDelay(double s) override { delay_ = s; }
    lyric::video::VideoInfo videoInfo() const override { return info; }

    bool endOfFile() const override { return ended_; }
    std::string lastError() const override { return error; }
    void processEvents() override { ++eventPumps; }

    // ---- test controls ----
    void advance(double seconds) { position_ += seconds; }
    void finish() { ended_ = true; }

    double durationOnLoad = 600.0;
    bool refuseLoads = false;
    std::vector<std::string> loaded;
    std::vector<std::pair<double, bool>> seeks;
    std::vector<int> audioCalls;
    std::vector<int> subCalls;
    std::vector<lyric::video::VideoTrack> trackList;
    lyric::video::VideoInfo info;
    std::string error;
    double volume = 100.0;
    bool stopped = false;
    int eventPumps = 0;

private:
    std::string file_;
    double position_ = 0.0;
    double duration_ = 0.0;
    bool ended_ = false;
    bool paused_ = false;
    int audio_ = 1;
    int sub_ = 0;
    double delay_ = 0.0;
};

} // namespace lyric::testing
