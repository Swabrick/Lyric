#include "Lyric/core/AudioOutput.hpp"

#include "AudioDeviceIds.hpp"

#include "miniaudio.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

namespace lyric::core {

// The real definition of AudioOutputImpl - only visible in this file.
class AudioOutputImpl {
public:
    ma_context context{};
    bool contextReady = false;
    bool nullBackend = false;

    std::unique_ptr<ma_device> device;   // null while nothing is open
    bool running = false;                // the device is started (not just opened)
    RingBuffer<float>* source = nullptr;
    std::string preferredId;             // what to open next ("" = default)
    std::string openedId;                // what is open now
    int openRate = 0;
    int openChannels = 0;

    // Serialises start/stop/switch/discard (never taken by the audio callback).
    std::mutex deviceMutex;
    mutable std::mutex routeMutex;
    AudioRouteInfo routeInfo;

    // Written by other threads, read by the audio callback.
    std::atomic<bool> paused{false};
    std::atomic<float> targetVolume{1.0f};
    std::atomic<std::uint32_t> flushRequested{0};
    std::atomic<std::uint32_t> flushDone{0};
    std::atomic<bool> streaming{false};
    std::atomic<bool> expectRunning{false};  // we asked it to run: a stop notification then means it was lost
    std::atomic<bool> lost{false};
    std::atomic<std::uint64_t> underruns{0};

    // Touched only by the audio callback.
    float appliedVolume = 1.0f;
    bool primed = false;  // some audio has played since the last start/flush (so an empty queue is a real underrun)

    bool ensureContext() {
        if (contextReady) {
            return true;
        }
        ma_result r;
        if (nullBackend) {
            const ma_backend only[] = {ma_backend_null};
            r = ma_context_init(only, 1, nullptr, &context);
        } else {
            r = ma_context_init(nullptr, 0, nullptr, &context);
        }
        contextReady = r == MA_SUCCESS;
        return contextReady;
    }

    void releaseContext() {
        if (contextReady) {
            ma_context_uninit(&context);
            contextReady = false;
        }
    }
};

namespace {

void notificationCallback(const ma_device_notification* n) {
    auto* impl = static_cast<AudioOutputImpl*>(n->pDevice->pUserData);
    if (n->type == ma_device_notification_type_stopped && impl->expectRunning.load(std::memory_order_acquire)) {
        impl->lost.store(true, std::memory_order_release);  // stopped without our asking: unplugged or reset
    }
}

// Called on miniaudio's own audio thread whenever the device needs more samples. Must never block - that's the
// whole reason we're pulling from a lock-free RingBuffer instead of, say, a mutex-protected queue.
void dataCallback(ma_device* device, void* output, const void* /*input*/, ma_uint32 frameCount) {
    auto* impl = static_cast<AudioOutputImpl*>(device->pUserData);
    auto* out = static_cast<float*>(output);
    const ma_uint32 channelCount = device->playback.channels;
    const std::size_t totalSamples = static_cast<std::size_t>(frameCount) * channelCount;

    // A flush request wins over everything, even pause: throw away what is queued (the producer is guaranteed
    // not to be pushing right now) and output silence for this buffer.
    const std::uint32_t requested = impl->flushRequested.load(std::memory_order_acquire);
    if (requested != impl->flushDone.load(std::memory_order_relaxed)) {
        float scrap[2048];
        while (impl->source->popMany(scrap, 2048) != 0) {
        }
        impl->primed = false;
        impl->flushDone.store(requested, std::memory_order_release);
        std::fill(out, out + totalSamples, 0.0f);
        return;
    }

    if (impl->paused.load(std::memory_order_relaxed)) {
        std::fill(out, out + totalSamples, 0.0f);  // keep the queued audio for resume
        return;
    }

    // One bulk pop instead of a pop per sample.
    const std::size_t got = impl->source->popMany(out, totalSamples);
    if (got < totalSamples) {
        std::fill(out + got, out + totalSamples, 0.0f);  // underrun (or end of the queue): silence for the rest
        if (impl->primed && impl->streaming.load(std::memory_order_relaxed)) {
            impl->underruns.fetch_add(1, std::memory_order_relaxed);
        }
    }
    if (got != 0) {
        impl->primed = true;
    }

    // Volume, ramped linearly across this buffer so a change never clicks.
    const float target = impl->targetVolume.load(std::memory_order_relaxed);
    const float from = impl->appliedVolume;
    if (from != 1.0f || target != 1.0f) {
        const float step = (target - from) / static_cast<float>(frameCount);
        float gain = from;
        for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
            gain += step;
            float* f = out + static_cast<std::size_t>(frame) * channelCount;
            for (ma_uint32 ch = 0; ch < channelCount; ++ch) {
                f[ch] *= gain;
            }
        }
    }
    impl->appliedVolume = target;
}

const char* formatName(ma_format f) {
    switch (f) {
    case ma_format_f32: return "f32";
    case ma_format_s32: return "s32";
    case ma_format_s24: return "s24";
    case ma_format_s16: return "s16";
    case ma_format_u8: return "u8";
    default: return "unknown";
    }
}

// Opens (does not start) a device. Returns null on failure and fills `error`.
std::unique_ptr<ma_device> openDevice(AudioOutputImpl& impl, const std::string& id, int sampleRate, int channels,
                                      std::string& error) {
    ma_device_id deviceId{};
    const bool haveId = !id.empty() && decodeDeviceId(id, &deviceId, sizeof deviceId);
    if (!id.empty() && !haveId) {
        error = "That output device id is not valid.";
        return nullptr;
    }
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = static_cast<ma_uint32>(channels);
    config.playback.pDeviceID = haveId ? &deviceId : nullptr;
    config.sampleRate = static_cast<ma_uint32>(sampleRate);
    config.dataCallback = dataCallback;
    config.notificationCallback = notificationCallback;
    config.pUserData = &impl;
    // We fill every sample of every callback and cope with any callback size.
    config.noPreSilencedOutputBuffer = MA_TRUE;
    config.noFixedSizedCallback = MA_TRUE;
    // If the device runs at another rate, convert well (the default filter order is low).
    config.resampling.algorithm = ma_resample_algorithm_linear;
    config.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;

    auto device = std::make_unique<ma_device>();
    const bool haveContext = impl.ensureContext();
    if (ma_device_init(haveContext ? &impl.context : nullptr, &config, device.get()) != MA_SUCCESS) {
        error = haveId ? "That output device could not be opened." : "The default output device could not be opened.";
        return nullptr;
    }
    return device;
}

void fillRoute(AudioOutputImpl& impl, const ma_device& device, const std::string& id, int reqRate, int reqChannels) {
    std::lock_guard<std::mutex> lock(impl.routeMutex);
    AudioRouteInfo r;
    r.open = true;
    r.deviceId = id;
    r.deviceName = device.playback.name;
    r.backend = ma_get_backend_name(device.pContext->backend);
    r.shareMode = device.playback.shareMode == ma_share_mode_exclusive ? "exclusive"
                  : device.playback.shareMode == ma_share_mode_shared ? "shared" : "unknown";
    r.format = formatName(device.playback.internalFormat);
    r.sampleRate = static_cast<int>(device.playback.internalSampleRate);
    r.channels = static_cast<int>(device.playback.internalChannels);
    r.requestedSampleRate = reqRate;
    r.requestedChannels = reqChannels;
    r.periodFrames = static_cast<int>(device.playback.internalPeriodSizeInFrames);
    r.periods = static_cast<int>(device.playback.internalPeriods);
    r.bufferMs = r.sampleRate > 0 ? 1000.0 * r.periodFrames * r.periods / r.sampleRate : 0.0;
    r.converting = r.sampleRate != reqRate || r.channels != reqChannels;
    impl.routeInfo = r;
}

}  // namespace

AudioOutput::AudioOutput() : impl_(new AudioOutputImpl()) {}

AudioOutput::~AudioOutput() {
    close();
    impl_->releaseContext();
    delete impl_;
}

void AudioOutput::useNullBackendForTesting(bool on) {
    impl_->nullBackend = on;
}

bool AudioOutput::start(RingBuffer<float>& source, int sampleRate, int channelCount) {
    std::lock_guard<std::mutex> lock(impl_->deviceMutex);
    impl_->source = &source;
    impl_->lost.store(false);
    impl_->underruns.store(0);
    impl_->primed = false;
    impl_->appliedVolume = impl_->targetVolume.load();

    // Reuse the parked device when it is the same route: no second device open.
    const bool reusable = impl_->device && impl_->openedId == impl_->preferredId && impl_->openRate == sampleRate &&
                          impl_->openChannels == channelCount;
    if (!reusable && impl_->device) {
        ma_device_uninit(impl_->device.get());
        impl_->device.reset();
        impl_->running = false;
    }
    if (!impl_->device) {
        std::string error;
        impl_->device = openDevice(*impl_, impl_->preferredId, sampleRate, channelCount, error);
        if (!impl_->device && !impl_->preferredId.empty()) {
            // The chosen device is gone: fall back to the system default rather than staying silent.
            std::cerr << "AudioOutput: " << error << " Falling back to the default device.\n";
            impl_->device = openDevice(*impl_, "", sampleRate, channelCount, error);
            if (impl_->device) {
                impl_->preferredId.clear();
            }
        }
        if (!impl_->device) {
            std::cerr << "AudioOutput: failed to initialize playback device\n";
            std::lock_guard<std::mutex> rl(impl_->routeMutex);
            impl_->routeInfo = AudioRouteInfo{};
            impl_->routeInfo.lastError = error;
            return false;
        }
        impl_->openedId = impl_->preferredId;
        impl_->openRate = sampleRate;
        impl_->openChannels = channelCount;
        fillRoute(*impl_, *impl_->device, impl_->openedId, sampleRate, channelCount);
    }

    impl_->device->pUserData = impl_;
    impl_->expectRunning.store(true, std::memory_order_release);
    if (ma_device_start(impl_->device.get()) != MA_SUCCESS) {
        // A parked device can have gone stale (the system default changed meanwhile): open it afresh once.
        ma_device_uninit(impl_->device.get());
        impl_->device.reset();
        std::string error;
        impl_->device = openDevice(*impl_, impl_->preferredId, sampleRate, channelCount, error);
        if (!impl_->device || ma_device_start(impl_->device.get()) != MA_SUCCESS) {
            std::cerr << "AudioOutput: failed to start playback device\n";
            if (impl_->device) {
                ma_device_uninit(impl_->device.get());
                impl_->device.reset();
            }
            impl_->expectRunning.store(false);
            std::lock_guard<std::mutex> rl(impl_->routeMutex);
            impl_->routeInfo = AudioRouteInfo{};
            impl_->routeInfo.lastError = "The output device could not be started.";
            return false;
        }
        impl_->openedId = impl_->preferredId;
        impl_->openRate = sampleRate;
        impl_->openChannels = channelCount;
        fillRoute(*impl_, *impl_->device, impl_->openedId, sampleRate, channelCount);
    }
    impl_->running = true;
    return true;
}

void AudioOutput::stop() {
    std::lock_guard<std::mutex> lock(impl_->deviceMutex);
    if (impl_->device && impl_->running) {
        impl_->expectRunning.store(false, std::memory_order_release);
        ma_device_stop(impl_->device.get());  // returns once the audio callback has finished
        impl_->running = false;
    }
}

void AudioOutput::close() {
    std::lock_guard<std::mutex> lock(impl_->deviceMutex);
    if (impl_->device) {
        impl_->expectRunning.store(false, std::memory_order_release);
        ma_device_uninit(impl_->device.get());
        impl_->device.reset();
        impl_->running = false;
    }
    std::lock_guard<std::mutex> rl(impl_->routeMutex);
    impl_->routeInfo.open = false;
}

void AudioOutput::setPaused(bool paused) {
    impl_->paused.store(paused, std::memory_order_relaxed);
}

void AudioOutput::setVolume(float linearGain) {
    impl_->targetVolume.store(std::clamp(linearGain, 0.0f, 1.0f), std::memory_order_relaxed);
}

void AudioOutput::setStreaming(bool streaming) {
    impl_->streaming.store(streaming, std::memory_order_relaxed);
}

void AudioOutput::discardBuffered() {
    std::lock_guard<std::mutex> lock(impl_->deviceMutex);
    if (!impl_->device || !impl_->running) {
        // Nothing is consuming: the caller owns the buffer and drops it itself.
        if (impl_->source) {
            float scrap[2048];
            while (impl_->source->popMany(scrap, 2048) != 0) {
            }
        }
        return;
    }
    const std::uint32_t request = impl_->flushRequested.fetch_add(1, std::memory_order_acq_rel) + 1;
    // The callback services the request within one device buffer (~10 ms). The timeout only matters if the
    // device stalls; we must not hang the engine.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (impl_->flushDone.load(std::memory_order_acquire) != request &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool AudioOutput::selectDevice(const std::string& id) {
    std::lock_guard<std::mutex> lock(impl_->deviceMutex);
    if (id == impl_->preferredId && impl_->device && impl_->openedId == id && !impl_->lost.load()) {
        return true;
    }
    if (!impl_->device) {
        // Nothing open: only remember the choice (a probe here would slow the application's start). start() opens
        // it, and falls back to the default device if it cannot.
        impl_->preferredId = id;
        return true;
    }

    // 1. Open the new route (not started) while the old one keeps playing.
    std::string error;
    auto fresh = openDevice(*impl_, id, impl_->openRate, impl_->openChannels, error);
    if (!fresh) {
        std::lock_guard<std::mutex> rl(impl_->routeMutex);
        impl_->routeInfo.lastError = error;
        return false;
    }
    fresh->pUserData = impl_;

    // 2. Hand over. The ring buffer has exactly one consumer at a time: stop the old device (its callback has
    //    finished when this returns), start the new one.
    const bool wasRunning = impl_->running;
    if (wasRunning) {
        impl_->expectRunning.store(false, std::memory_order_release);
        ma_device_stop(impl_->device.get());
        impl_->expectRunning.store(true, std::memory_order_release);
        if (ma_device_start(fresh.get()) != MA_SUCCESS) {
            // 3. The new route would not start: go back to the old one.
            ma_device_uninit(fresh.get());
            ma_device_start(impl_->device.get());
            std::lock_guard<std::mutex> rl(impl_->routeMutex);
            impl_->routeInfo.lastError = "The new output device could not be started; the previous one was restored.";
            return false;
        }
    }
    ma_device_uninit(impl_->device.get());
    impl_->device = std::move(fresh);
    impl_->preferredId = id;
    impl_->openedId = id;
    impl_->lost.store(false);
    impl_->primed = false;
    impl_->appliedVolume = impl_->targetVolume.load();
    fillRoute(*impl_, *impl_->device, id, impl_->openRate, impl_->openChannels);
    return true;
}

AudioRouteInfo AudioOutput::route() const {
    AudioRouteInfo r;
    {
        std::lock_guard<std::mutex> lock(impl_->routeMutex);
        r = impl_->routeInfo;
    }
    r.lost = impl_->lost.load(std::memory_order_acquire);
    r.underruns = impl_->underruns.load(std::memory_order_relaxed);
    return r;
}

} // namespace lyric::core
