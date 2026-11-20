#pragma once

// Test helper: an IAudioSink that records everything the engine plays
// instead of sending it to a sound card.

#include "Lyric/core/IAudioSink.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

namespace lyric::testing {

class RecordingSink final : public lyric::core::IAudioSink {
public:
    /// `samplesPerMillisecond` limits how fast audio is consumed, to mimic a
    /// real device (8 for 8 kHz mono). 0 = as fast as the engine can produce.
    explicit RecordingSink(int samplesPerMillisecond = 0) : samplesPerMillisecond_(samplesPerMillisecond) {}

    ~RecordingSink() override { stop(); }

    /// Pretend to be a real sound device for the engine's purposes (it then counts a drained queue as an
    /// underrun and limits how long it waits on slow work). Only meaningful with a paced sink.
    void setRealTime(bool on) { realTime_ = on; }
    bool isRealTime() const override { return realTime_; }

    bool start(lyric::core::RingBuffer<float>& source, int /*sampleRate*/, int /*channelCount*/) override {
        stopping_ = false;
        thread_ = std::thread([this, &source]() {
            // Pacing is measured against the clock, not "sleep 1 ms per N
            // samples": Windows sleeps in ~15.6 ms steps, which would make a
            // "real-time" sink about 15x slower than real time. Instead,
            // credit accrues with elapsed time and any late wake-up catches up
            // in a burst (capped, so a pause doesn't bank minutes of credit).
            auto lastCheck = std::chrono::steady_clock::now();
            double credit = 0.0;
            const double maxCredit = static_cast<double>(samplesPerMillisecond_) * 50.0;  // 50 ms burst
            for (;;) {
                // Honour a discardBuffered() request first, even while paused.
                const std::uint32_t requested = flushRequested_.load(std::memory_order_acquire);
                if (requested != flushDone_.load(std::memory_order_relaxed)) {
                    float dropped = 0.0f;
                    while (source.pop(dropped)) {
                    }
                    flushDone_.store(requested, std::memory_order_release);
                    continue;
                }
                if (paused_ && !stopping_) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
                if (samplesPerMillisecond_ > 0 && !stopping_) {
                    const auto now = std::chrono::steady_clock::now();
                    credit = std::min(maxCredit,
                                      credit + std::chrono::duration<double, std::milli>(now - lastCheck).count() *
                                                   samplesPerMillisecond_);
                    lastCheck = now;
                    if (credit < 1.0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        continue;
                    }
                }
                float sample = 0.0f;
                if (source.pop(sample)) {
                    credit -= 1.0;
                    samples_.push_back(sample * volume_.load());
                    recordedCount_.store(samples_.size(), std::memory_order_release);
                } else if (stopping_) {
                    return;  // everything the engine produced has been consumed
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        });
        return true;
    }

    void stop() override {
        stopping_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    void setPaused(bool paused) override { paused_ = paused; }
    void setVolume(float linearGain) override { volume_ = linearGain; }
    void discardBuffered() override {
        const std::uint32_t request = flushRequested_.fetch_add(1) + 1;
        while (flushDone_.load(std::memory_order_acquire) != request) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    /// Everything played. Only read after stop().
    const std::vector<float>& samples() const { return samples_; }

    /// How many samples have been "played" so far; safe to read at any time.
    std::size_t recordedCount() const { return recordedCount_.load(std::memory_order_acquire); }

private:
    bool realTime_ = false;
    int samplesPerMillisecond_;
    std::atomic<bool> stopping_{false};
    std::atomic<bool> paused_{false};
    std::atomic<float> volume_{1.0f};
    std::atomic<std::uint32_t> flushRequested_{0};
    std::atomic<std::uint32_t> flushDone_{0};
    std::atomic<std::size_t> recordedCount_{0};
    std::thread thread_;
    std::vector<float> samples_;
};

} // namespace lyric::testing
