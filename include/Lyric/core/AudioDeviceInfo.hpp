#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lyric::core {

/// One playback device as the operating system reports it. The id is OPAQUE (a backend-specific identifier,
/// hex-encoded): store it, compare it, pass it back; never interpret it. Only facts the backend actually exposes
/// are filled in; empty lists mean "not reported", not "unsupported".
struct AudioDeviceInfo {
    std::string id;
    std::string name;
    std::string backend;       ///< "WASAPI", "ALSA", "PulseAudio", "Core Audio", ...
    bool isDefault = false;
    bool isAvailable = true;
    std::vector<int> sampleRates;     ///< native rates the device lists (may be empty)
    std::vector<int> channelCounts;   ///< native channel counts the device lists (may be empty)
    std::vector<std::string> formats; ///< "f32", "s16", "s24", "s32", "u8" (may be empty)
};

/// What an OPEN output route actually negotiated: the truth to show in the UI, not the saved preference.
struct AudioRouteInfo {
    bool open = false;
    bool lost = false;             ///< the device stopped without being asked (unplugged, driver reset)
    std::string deviceId;          ///< empty = the system default
    std::string deviceName;
    std::string backend;
    std::string shareMode = "unknown";  ///< "shared" | "exclusive" | "unknown"
    std::string format;            ///< the device's own sample format
    int sampleRate = 0;            ///< what the device runs at
    int channels = 0;
    int requestedSampleRate = 0;   ///< what the engine produces
    int requestedChannels = 0;
    int periodFrames = 0;          ///< one device period
    int periods = 0;
    double bufferMs = 0.0;         ///< period * periods: the device-side buffer
    bool converting = false;       ///< the engine's rate/channels differ from the device's: miniaudio converts
    std::uint64_t underruns = 0;   ///< device callbacks that found the queue empty while playback was running
    std::string lastError;
};

}  // namespace lyric::core
