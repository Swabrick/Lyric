#include "Lyric/video/MpvPlayer.hpp"

#include <mpv/client.h>

#include <cstdint>
#include <cstdio>
#include <iostream>

namespace lyric::video {

struct MpvPlayer::Impl {
    mpv_handle* handle = nullptr;
};

MpvPlayer::MpvPlayer() : impl_(new Impl()) {}

MpvPlayer::~MpvPlayer() {
    if (impl_->handle) {
        mpv_terminate_destroy(impl_->handle);
    }
    delete impl_;
}

bool MpvPlayer::initialize(void* windowHandle) {
    impl_->handle = mpv_create();
    if (!impl_->handle) {
        std::cerr << "MpvPlayer: mpv_create() failed\n";
        return false;
    }

    // Embed mpv's own rendering directly into our native window, rather
    // than using the separate render API - simpler and sufficient for a
    // dedicated video area.
    std::int64_t wid = reinterpret_cast<std::int64_t>(windowHandle);
    mpv_set_option(impl_->handle, "wid", MPV_FORMAT_INT64, &wid);

    // Hardware decode: lets mpv pick the best available GPU decoder
    // (D3D11VA/DXVA2 on Windows) automatically. Combined with mpv's
    // default "gpu-next" video output, decoded frames stay on the GPU the
    // entire way from decode to present - no system-RAM copy. Confirmed
    // working: d3d11va via Intel UHD Graphics on this machine.
    mpv_set_option_string(impl_->handle, "hwdec", "auto");

    if (mpv_initialize(impl_->handle) < 0) {
        std::cerr << "MpvPlayer: mpv_initialize() failed\n";
        mpv_terminate_destroy(impl_->handle);
        impl_->handle = nullptr;
        return false;
    }

    // Only warnings/errors by default - verbose ("v") is what we used to
    // diagnose hwdec activation; flip it back to "v" temporarily any time
    // something needs deeper investigation.
    mpv_request_log_messages(impl_->handle, "warn");

    return true;
}

bool MpvPlayer::loadFile(const std::string& path) {
    const char* args[] = {"loadfile", path.c_str(), nullptr};
    return mpv_command(impl_->handle, args) >= 0;
}

void MpvPlayer::play() {
    int flag = 0;
    mpv_set_property(impl_->handle, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::pause() {
    int flag = 1;
    mpv_set_property(impl_->handle, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::togglePause() {
    if (isPaused()) {
        play();
    } else {
        pause();
    }
}

void MpvPlayer::seek(double seconds, bool relative) {
    char secondsStr[64];
    std::snprintf(secondsStr, sizeof(secondsStr), "%f", seconds);
    const char* args[] = {"seek", secondsStr, relative ? "relative" : "absolute", nullptr};
    mpv_command(impl_->handle, args);
}

void MpvPlayer::setVolume(double volumePercent) {
    mpv_set_property(impl_->handle, "volume", MPV_FORMAT_DOUBLE, &volumePercent);
}

double MpvPlayer::position() const {
    double value = 0.0;
    mpv_get_property(impl_->handle, "time-pos", MPV_FORMAT_DOUBLE, &value);
    return value;
}

double MpvPlayer::duration() const {
    double value = 0.0;
    mpv_get_property(impl_->handle, "duration", MPV_FORMAT_DOUBLE, &value);
    return value;
}

bool MpvPlayer::isPaused() const {
    int flag = 0;
    mpv_get_property(impl_->handle, "pause", MPV_FORMAT_FLAG, &flag);
    return flag != 0;
}

std::string MpvPlayer::hwdecCurrent() const {
    char* value = mpv_get_property_string(impl_->handle, "hwdec-current");
    std::string result = value ? value : "";
    if (value) {
        mpv_free(value);
    }
    return result;
}

void MpvPlayer::processEvents() {
    while (true) {
        mpv_event* event = mpv_wait_event(impl_->handle, 0);
        if (event->event_id == MPV_EVENT_NONE) {
            break;
        }

        if (event->event_id == MPV_EVENT_LOG_MESSAGE) {
            auto* message = static_cast<mpv_event_log_message*>(event->data);
            // message->text already ends with its own newline.
            std::cerr << "[mpv/" << message->prefix << "] " << message->text;
            continue;
        }
        // Not doing anything with other specific events yet - Module 5's
        // UI will hook property-change notifications (position, pause
        // state, etc.) into this same loop once it exists.
    }
}

} // namespace lyric::video
