#pragma once

#include "Lyric/core/AudioDeviceInfo.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// Finds the playback devices. Opens a private backend context for the call, so it can run on any thread that is
/// NOT the audio thread (it is not real-time safe: it talks to the operating system and allocates).
class AudioDeviceManager {
public:
    struct Listing {
        std::vector<AudioDeviceInfo> devices;
        std::string backend;  ///< the backend that answered
        std::string error;    ///< empty on success
    };

    /// `queryFormats` also asks each device for its native formats (slower on some backends).
    /// `forceNullBackend` is for tests: lists miniaudio's built-in silent device.
    static Listing listPlaybackDevices(bool queryFormats = true, bool forceNullBackend = false);

    static const AudioDeviceInfo* findById(const Listing& listing, const std::string& id);
    static const AudioDeviceInfo* defaultDevice(const Listing& listing);

    /// "48 kHz · Stereo" and friends.
    static std::string describeFormat(int sampleRate, int channels);
};

}  // namespace lyric::core
