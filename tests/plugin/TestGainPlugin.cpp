// A tiny example plugin used by the test suite: an audio filter that halves
// the volume. It doubles as a worked example for plugin authors - note that
// it includes only the C header and uses nothing from Lyric's C++ code.
//
// Built twice by tests/CMakeLists.txt: normally, and with
// LYRIC_TEST_PLUGIN_BAD_VERSION defined, which lies about its API version so
// the host's version check can be tested.

#include "Lyric/plugin/lyric_plugin.h"

#include <cstdlib>

namespace {

struct Instance {
    float gain;
    int32_t channelCount;
};

void* createFilter(int32_t /*sampleRate*/, int32_t channelCount) {
    if (channelCount <= 0) {
        return nullptr;
    }
    auto* instance = static_cast<Instance*>(std::malloc(sizeof(Instance)));
    if (instance != nullptr) {
        instance->gain = 0.5f;
        instance->channelCount = channelCount;
    }
    return instance;
}

void processFilter(void* handle, float* interleaved, int32_t frameCount) {
    const auto* instance = static_cast<const Instance*>(handle);
    const int64_t total = static_cast<int64_t>(frameCount) * instance->channelCount;
    for (int64_t i = 0; i < total; ++i) {
        interleaved[i] *= instance->gain;
    }
}

void destroyFilter(void* handle) {
    std::free(handle);
}

const LyricAudioFilterApi kFilterApi = {
    sizeof(LyricAudioFilterApi),
    createFilter,
    processFilter,
    destroyFilter,
};

#ifdef LYRIC_TEST_PLUGIN_BAD_VERSION
constexpr uint32_t kApiVersion = 999u;
#else
constexpr uint32_t kApiVersion = LYRIC_PLUGIN_API_VERSION;
#endif

const LyricPluginDescriptor kDescriptor = {
    sizeof(LyricPluginDescriptor),
    kApiVersion,
    LYRIC_PLUGIN_TYPE_AUDIO_FILTER,
    "Test Gain",
    "Lyric test suite",
    "1.0",
    &kFilterApi,
    nullptr,
    nullptr,
};

} // namespace

extern "C" LYRIC_PLUGIN_EXPORT const LyricPluginDescriptor* lyric_plugin_get_descriptor(void) {
    return &kDescriptor;
}
