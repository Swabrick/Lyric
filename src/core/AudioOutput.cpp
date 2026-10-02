#include "Lyric/core/AudioOutput.hpp"

#include "miniaudio.h"

#include <iostream>

namespace lyric::core {

// The real definition of AudioOutputImpl - only visible in this file.
class AudioOutputImpl {
public:
    ma_device device{};
    bool deviceInitialized = false;
    RingBuffer<float>* source = nullptr;
};

namespace {

// Called on miniaudio's own audio thread whenever the device needs more
// samples. Must never block - that's the whole reason we're pulling from a
// lock-free RingBuffer instead of, say, a mutex-protected queue. This is a
// plain (non-member) function because miniaudio's C API requires a plain
// function pointer, which is exactly why AudioOutputImpl isn't a private
// nested type: this function needs to see its contents.
void dataCallback(ma_device* device, void* output, const void* /*input*/, ma_uint32 frameCount) {
    auto* impl = static_cast<AudioOutputImpl*>(device->pUserData);
    auto* out = static_cast<float*>(output);
    const ma_uint32 channelCount = device->playback.channels;
    const ma_uint32 totalSamples = frameCount * channelCount;

    ma_uint32 written = 0;
    for (; written < totalSamples; ++written) {
        if (!impl->source->pop(out[written])) {
            break; // underrun - fill whatever's left with silence below
        }
    }
    for (; written < totalSamples; ++written) {
        out[written] = 0.0f;
    }
}

} // namespace

AudioOutput::AudioOutput() : impl_(new AudioOutputImpl()) {}

AudioOutput::~AudioOutput() {
    stop();
    delete impl_;
}

bool AudioOutput::start(RingBuffer<float>& source, int sampleRate, int channelCount) {
    impl_->source = &source;

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = static_cast<ma_uint32>(channelCount);
    config.sampleRate = static_cast<ma_uint32>(sampleRate);
    config.dataCallback = dataCallback;
    config.pUserData = impl_;

    if (ma_device_init(nullptr, &config, &impl_->device) != MA_SUCCESS) {
        std::cerr << "AudioOutput: failed to initialize playback device\n";
        return false;
    }
    impl_->deviceInitialized = true;

    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        std::cerr << "AudioOutput: failed to start playback device\n";
        stop();
        return false;
    }

    return true;
}

void AudioOutput::stop() {
    if (impl_->deviceInitialized) {
        ma_device_uninit(&impl_->device);
        impl_->deviceInitialized = false;
    }
}

} // namespace lyric::core
