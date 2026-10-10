#include "Lyric/core/AudioOutput.hpp"

#include "miniaudio.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>

namespace lyric::core {

// The real definition of AudioOutputImpl - only visible in this file.
class AudioOutputImpl {
public:
    ma_device device{};
    bool deviceInitialized = false;
    RingBuffer<float>* source = nullptr;

    // Written by other threads, read by the audio callback.
    std::atomic<bool> paused{false};
    std::atomic<float> targetVolume{1.0f};
    std::atomic<std::uint32_t> flushRequested{0};
    std::atomic<std::uint32_t> flushDone{0};

    // Touched only by the audio callback.
    float appliedVolume = 1.0f;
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

    // A flush request wins over everything, even pause: throw away what is
    // queued (the producer is guaranteed not to be pushing right now) and
    // output silence for this buffer.
    const std::uint32_t requested = impl->flushRequested.load(std::memory_order_acquire);
    if (requested != impl->flushDone.load(std::memory_order_relaxed)) {
        float discarded = 0.0f;
        while (impl->source->pop(discarded)) {
        }
        impl->flushDone.store(requested, std::memory_order_release);
        std::fill(out, out + totalSamples, 0.0f);
        return;
    }

    if (impl->paused.load(std::memory_order_relaxed)) {
        std::fill(out, out + totalSamples, 0.0f);  // keep the queued audio for resume
        return;
    }

    ma_uint32 written = 0;
    for (; written < totalSamples; ++written) {
        if (!impl->source->pop(out[written])) {
            break; // underrun - fill whatever's left with silence below
        }
    }
    for (; written < totalSamples; ++written) {
        out[written] = 0.0f;
    }

    // Volume, ramped linearly across this buffer so a change never clicks.
    const float target = impl->targetVolume.load(std::memory_order_relaxed);
    const float from = impl->appliedVolume;
    if (from != 1.0f || target != 1.0f) {
        for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
            const float gain = from + (target - from) * static_cast<float>(frame + 1) / static_cast<float>(frameCount);
            for (ma_uint32 ch = 0; ch < channelCount; ++ch) {
                out[frame * channelCount + ch] *= gain;
            }
        }
    }
    impl->appliedVolume = target;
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

void AudioOutput::setPaused(bool paused) {
    impl_->paused.store(paused, std::memory_order_relaxed);
}

void AudioOutput::setVolume(float linearGain) {
    impl_->targetVolume.store(std::clamp(linearGain, 0.0f, 1.0f), std::memory_order_relaxed);
}

void AudioOutput::discardBuffered() {
    if (!impl_->deviceInitialized) {
        return;
    }
    const std::uint32_t request = impl_->flushRequested.fetch_add(1, std::memory_order_acq_rel) + 1;
    // The callback services the request within one device buffer (~10 ms).
    // The timeout only matters if the device stalls; we must not hang the engine.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (impl_->flushDone.load(std::memory_order_acquire) != request &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

} // namespace lyric::core
