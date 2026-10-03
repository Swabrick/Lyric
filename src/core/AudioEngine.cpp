#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/AudioDecoder.hpp"

#include <chrono>
#include <iostream>
#include <vector>

namespace lyric::core {

AudioEngine::AudioEngine() : outputBuffer_(kOutputBufferCapacity) {}

AudioEngine::~AudioEngine() {
    stop();
}

bool AudioEngine::prepare(double sampleRate, int channelCount) {
    if (running_) {
        return false; // don't reconfigure while playing
    }

    sampleRate_ = sampleRate;
    channelCount_ = channelCount;

    eq_.prepare(sampleRate_, channelCount_);
    if (channelCount_ == 2) {
        bs2b_.prepare(sampleRate_);
    }

    prepared_ = true;
    return true;
}

void AudioEngine::enqueue(const std::string& path) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.push_back(path);
}

void AudioEngine::clearQueue() {
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.clear();
}

bool AudioEngine::start() {
    if (!prepared_ || running_) {
        return false;
    }

    if (!output_.start(outputBuffer_, static_cast<int>(sampleRate_), channelCount_)) {
        return false;
    }

    stopRequested_ = false;
    running_ = true;
    engineThread_ = std::thread(&AudioEngine::runEngineThread, this);
    return true;
}

void AudioEngine::stop() {
    stopRequested_ = true;
    if (engineThread_.joinable()) {
        engineThread_.join();
    }
    output_.stop();
    running_ = false;
}

bool AudioEngine::isRunning() const {
    return running_;
}

void AudioEngine::setEqBandGain(int bandIndex, double gainDb) {
    eq_.setBandGain(bandIndex, gainDb);
}

void AudioEngine::setBs2bPreset(BS2B::Preset preset) {
    bs2b_.prepare(sampleRate_, preset); // re-preparing resets filter state - acceptable for a preset change
}

void AudioEngine::runEngineThread() {
    while (!stopRequested_) {
        std::string nextPath;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (queue_.empty()) {
                break; // nothing left to play
            }
            nextPath = queue_.front();
            queue_.pop_front();
        }

        AudioDecoder decoder;
        AudioDecoder::StreamInfo info;

        auto onSamples = [this](const float* samples, int sampleCount) {
            std::vector<float> block(
                samples, samples + (static_cast<std::size_t>(sampleCount) * static_cast<std::size_t>(channelCount_)));

            eq_.process(block.data(), sampleCount);
            if (channelCount_ == 2) {
                bs2b_.process(block.data(), sampleCount);
            }

            for (float sample : block) {
                while (!outputBuffer_.push(sample) && !stopRequested_) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                if (stopRequested_) {
                    break;
                }
            }
        };

        auto shouldContinue = [this]() { return !stopRequested_.load(); };

        bool ok = decoder.decode(nextPath, info, onSamples, shouldContinue);
        if (!ok && !stopRequested_) {
            std::cerr << "AudioEngine: failed to decode '" << nextPath << "', skipping\n";
        }
    }

    running_ = false;
}

} // namespace lyric::core
