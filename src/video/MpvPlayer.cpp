#include "Lyric/video/MpvPlayer.hpp"

#include <mpv/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

namespace lyric::video {

struct MpvPlayer::Impl {
    mpv_handle* handle = nullptr;
    bool ended = false;
    std::string error;
    bool streamsLoaded = false;      // the options of the last loadStreams() are still set
    std::string defaultUserAgent;
};

namespace {

std::string stringProperty(mpv_handle* h, const char* name) {
    if (!h) {
        return {};
    }
    char* value = mpv_get_property_string(h, name);
    std::string result = value ? value : "";
    if (value) {
        mpv_free(value);
    }
    return result;
}

double doubleProperty(mpv_handle* h, const char* name, double fallback = 0.0) {
    double value = fallback;
    if (!h || mpv_get_property(h, name, MPV_FORMAT_DOUBLE, &value) < 0) {
        return fallback;
    }
    return value;
}

int64_t intProperty(mpv_handle* h, const char* name, int64_t fallback = 0) {
    int64_t value = fallback;
    if (!h || mpv_get_property(h, name, MPV_FORMAT_INT64, &value) < 0) {
        return fallback;
    }
    return value;
}

const mpv_node* mapField(const mpv_node& map, const char* key) {
    if (map.format != MPV_FORMAT_NODE_MAP) {
        return nullptr;
    }
    for (int i = 0; i < map.u.list->num; ++i) {
        if (std::strcmp(map.u.list->keys[i], key) == 0) {
            return &map.u.list->values[i];
        }
    }
    return nullptr;
}

std::string nodeString(const mpv_node& map, const char* key) {
    const mpv_node* n = mapField(map, key);
    return (n && n->format == MPV_FORMAT_STRING && n->u.string) ? n->u.string : "";
}

bool nodeFlag(const mpv_node& map, const char* key) {
    const mpv_node* n = mapField(map, key);
    return n && n->format == MPV_FORMAT_FLAG && n->u.flag != 0;
}

int nodeInt(const mpv_node& map, const char* key) {
    const mpv_node* n = mapField(map, key);
    return (n && n->format == MPV_FORMAT_INT64) ? static_cast<int>(n->u.int64) : 0;
}

} // namespace

MpvPlayer::MpvPlayer() : impl_(new Impl()) {}

MpvPlayer::~MpvPlayer() {
    if (impl_->handle) {
        mpv_terminate_destroy(impl_->handle);
    }
    delete impl_;
}

void MpvPlayer::setInitOption(const std::string& name, const std::string& value) {
    initOptions_.emplace_back(name, value);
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
    if (windowHandle) {
        std::int64_t wid = reinterpret_cast<std::int64_t>(windowHandle);
        mpv_set_option(impl_->handle, "wid", MPV_FORMAT_INT64, &wid);
    }

    // Hardware decode: lets mpv pick the best available GPU decoder
    // (D3D11VA/DXVA2 on Windows) automatically. Combined with mpv's
    // default "gpu-next" video output, decoded frames stay on the GPU the
    // entire way from decode to present - no system-RAM copy. Confirmed
    // working: d3d11va via Intel UHD Graphics on this machine.
    mpv_set_option_string(impl_->handle, "hwdec", "auto");

    // The overlay window draws our own controls; mpv's on-screen controller and
    // key bindings would fight with them.
    mpv_set_option_string(impl_->handle, "osc", "no");
    mpv_set_option_string(impl_->handle, "input-default-bindings", "no");
    mpv_set_option_string(impl_->handle, "input-vo-keyboard", "no");
    mpv_set_option_string(impl_->handle, "cursor-autohide", "no");
    mpv_set_option_string(impl_->handle, "keep-open", "no");

    // Fast start and steady playback of online video. Everything here can be overridden by setInitOption().
    //  * a big read-ahead cache, and no waiting for it to fill before the picture starts
    mpv_set_option_string(impl_->handle, "cache", "yes");
    mpv_set_option_string(impl_->handle, "cache-pause-initial", "no");
    mpv_set_option_string(impl_->handle, "demuxer-max-bytes", "96MiB");
    mpv_set_option_string(impl_->handle, "demuxer-max-back-bytes", "24MiB");
    mpv_set_option_string(impl_->handle, "demuxer-readahead-secs", "30");
    //  * give up on a dead connection sooner, and pick up again where it stopped
    mpv_set_option_string(impl_->handle, "network-timeout", "12");
    mpv_set_option_string(impl_->handle, "stream-lavf-o", "reconnect=1,reconnect_streamed=1,reconnect_delay_max=4");
    //  * do not look around the folder for subtitle / sound files that belong to a video (slow on a network drive)
    mpv_set_option_string(impl_->handle, "sub-auto", "no");
    mpv_set_option_string(impl_->handle, "audio-file-auto", "no");
    //  * a picture that is late is dropped rather than slowing the sound down
    mpv_set_option_string(impl_->handle, "framedrop", "vo");
    //  * when mpv has to look a YouTube address up itself: H.264 + AAC up to 1080p first (the graphics chip decodes
    //    it, so playback starts fast and stays smooth), then anything up to 1080p, then the best single stream
    mpv_set_option_string(impl_->handle, "ytdl-format",
                          "bv*[height<=1080][vcodec^=avc1]+ba[acodec^=mp4a]/bv*[height<=1080]+ba/b[height<=1080]/b");

    for (const auto& [name, value] : initOptions_) {
        mpv_set_option_string(impl_->handle, name.c_str(), value.c_str());
    }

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

namespace {

// Sets the list option "audio-files" (the extra sound files of the next video) to exactly `files`.
void setAudioFiles(mpv_handle* h, const std::vector<std::string>& files) {
    std::vector<mpv_node> items(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        items[i].format = MPV_FORMAT_STRING;
        items[i].u.string = const_cast<char*>(files[i].c_str());
    }
    mpv_node_list list{};
    list.num = static_cast<int>(items.size());
    list.values = items.empty() ? nullptr : items.data();
    mpv_node node{};
    node.format = MPV_FORMAT_NODE_ARRAY;
    node.u.list = &list;
    mpv_set_property(h, "audio-files", MPV_FORMAT_NODE, &node);
}

} // namespace

bool MpvPlayer::loadFile(const std::string& path) {
    impl_->ended = false;
    impl_->error.clear();
    if (impl_->handle && impl_->streamsLoaded) {
        // The extra sound and the server's user agent belonged to the previous (streamed) video only.
        setAudioFiles(impl_->handle, {});
        mpv_set_property_string(impl_->handle, "user-agent", impl_->defaultUserAgent.c_str());
        impl_->streamsLoaded = false;
    }
    const char* args[] = {"loadfile", path.c_str(), nullptr};
    return impl_->handle && mpv_command(impl_->handle, args) >= 0;
}

bool MpvPlayer::loadStreams(const std::string& video, const std::string& audio, const std::string& userAgent) {
    if (!impl_->handle) {
        return false;
    }
    if (!impl_->streamsLoaded) {
        impl_->defaultUserAgent = stringProperty(impl_->handle, "user-agent");
    }
    impl_->ended = false;
    impl_->error.clear();
    // Options set before "loadfile" apply to it; loadFile() puts them back for the next, ordinary video.
    setAudioFiles(impl_->handle, audio.empty() ? std::vector<std::string>{} : std::vector<std::string>{audio});
    if (!userAgent.empty()) {
        mpv_set_property_string(impl_->handle, "user-agent", userAgent.c_str());
    }
    impl_->streamsLoaded = true;
    const char* args[] = {"loadfile", video.c_str(), nullptr};
    return mpv_command(impl_->handle, args) >= 0;
}

void MpvPlayer::stop() {
    if (impl_->handle) {
        const char* args[] = {"stop", nullptr};
        mpv_command(impl_->handle, args);
    }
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
    return doubleProperty(impl_->handle, "time-pos");
}

double MpvPlayer::duration() const {
    return doubleProperty(impl_->handle, "duration");
}

bool MpvPlayer::isPaused() const {
    int flag = 0;
    if (impl_->handle) {
        mpv_get_property(impl_->handle, "pause", MPV_FORMAT_FLAG, &flag);
    }
    return flag != 0;
}

std::string MpvPlayer::hwdecCurrent() const {
    return stringProperty(impl_->handle, "hwdec-current");
}

std::vector<VideoTrack> MpvPlayer::tracks() const {
    std::vector<VideoTrack> out;
    if (!impl_->handle) {
        return out;
    }
    mpv_node list{};
    if (mpv_get_property(impl_->handle, "track-list", MPV_FORMAT_NODE, &list) < 0) {
        return out;
    }
    if (list.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < list.u.list->num; ++i) {
            const mpv_node& t = list.u.list->values[i];
            VideoTrack track;
            track.id = nodeInt(t, "id");
            track.type = nodeString(t, "type");
            track.title = nodeString(t, "title");
            track.language = nodeString(t, "lang");
            track.codec = nodeString(t, "codec");
            track.selected = nodeFlag(t, "selected");
            track.isDefault = nodeFlag(t, "default");
            track.external = nodeFlag(t, "external");
            out.push_back(std::move(track));
        }
    }
    mpv_free_node_contents(&list);
    return out;
}

void MpvPlayer::setAudioTrack(int id) {
    if (!impl_->handle) {
        return;
    }
    if (id < 0) {
        mpv_set_property_string(impl_->handle, "aid", "auto");
    } else {
        int64_t v = id;
        mpv_set_property(impl_->handle, "aid", MPV_FORMAT_INT64, &v);
    }
}

void MpvPlayer::setSubtitleTrack(int id) {
    if (!impl_->handle) {
        return;
    }
    if (id <= 0) {
        mpv_set_property_string(impl_->handle, "sid", "no");
    } else {
        int64_t v = id;
        mpv_set_property(impl_->handle, "sid", MPV_FORMAT_INT64, &v);
    }
}

int MpvPlayer::audioTrack() const {
    return static_cast<int>(intProperty(impl_->handle, "current-tracks/audio/id", 0));
}

int MpvPlayer::subtitleTrack() const {
    return static_cast<int>(intProperty(impl_->handle, "current-tracks/sub/id", 0));
}

double MpvPlayer::subtitleDelay() const {
    return doubleProperty(impl_->handle, "sub-delay");
}

void MpvPlayer::setSubtitleDelay(double seconds) {
    if (impl_->handle) {
        mpv_set_property(impl_->handle, "sub-delay", MPV_FORMAT_DOUBLE, &seconds);
    }
}

VideoInfo MpvPlayer::videoInfo() const {
    VideoInfo info;
    if (!impl_->handle) {
        return info;
    }
    info.width = static_cast<int>(intProperty(impl_->handle, "video-params/w"));
    info.height = static_cast<int>(intProperty(impl_->handle, "video-params/h"));
    info.fps = doubleProperty(impl_->handle, "container-fps");
    if (info.fps <= 0.0) {
        info.fps = doubleProperty(impl_->handle, "estimated-vf-fps");
    }
    const std::string transfer = stringProperty(impl_->handle, "video-params/gamma");
    info.hdr = transfer == "pq" || transfer == "hlg";
    info.codec = stringProperty(impl_->handle, "video-codec");
    return info;
}

bool MpvPlayer::endOfFile() const {
    return impl_->ended;
}

std::string MpvPlayer::lastError() const {
    return impl_->error;
}

void MpvPlayer::processEvents() {
    while (impl_->handle) {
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
        if (event->event_id == MPV_EVENT_START_FILE) {
            impl_->ended = false;
            continue;
        }
        if (event->event_id == MPV_EVENT_END_FILE) {
            auto* end = static_cast<mpv_event_end_file*>(event->data);
            if (end->reason == MPV_END_FILE_REASON_EOF) {
                impl_->ended = true;
            } else if (end->reason == MPV_END_FILE_REASON_ERROR) {
                impl_->error = mpv_error_string(end->error);
            }
            continue;
        }
    }
}

} // namespace lyric::video
