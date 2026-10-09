#pragma once

// Test helper: an IAudioSink that records everything the engine plays
// instead of sending it to a sound card.

#include "Lyric/core/IAudioSink.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace lyric::testing {

class RecordingSink final : public lyric::core::IAudioSink {
public:
    /// `samplesPerMillisecond` limits how fast audio is consumed, to mimic a
    /// real device (8 for 8 kHz mono). 0 = as fast as the engine can produce.
    explicit RecordingSink(int samplesPerMillisecond = 0) : samplesPerMillisecond_(samplesPerMillisecond) {}

    ~RecordingSink() override { stop(); }

    bool start(lyric::core::RingBuffer<float>& source, int /*sampleRate*/, int /*channelCount*/) override {
        stopping_ = false;
        thread_ = std::thread([this, &source]() {
            int consumedThisMillisecond = 0;
            for (;;) {
                float sample = 0.0f;
                if (source.pop(sample)) {
                    samples_.push_back(sample);
                    if (samplesPerMillisecond_ > 0 && !stopping_ && ++consumedThisMillisecond >= samplesPerMillisecond_) {
                        consumedThisMillisecond = 0;
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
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

    /// Everything played. Only read after stop().
    const std::vector<float>& samples() const { return samples_; }

private:
    int samplesPerMillisecond_;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
    std::vector<float> samples_;
};

} // namespace lyric::testing
