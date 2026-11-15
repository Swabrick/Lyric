// The device layer, exercised on miniaudio's built-in silent "null" backend (no sound card needed).

#include "Lyric/core/AudioDeviceManager.hpp"
#include "Lyric/core/AudioOutput.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <vector>

using namespace lyric::core;

namespace {
bool waitUntil(const std::function<bool()>& c, double seconds = 5.0) {
    const auto begin = std::chrono::steady_clock::now();
    while (!c()) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > seconds) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}
}  // namespace

TEST(AudioDeviceManagerTest, ListsTheNullDeviceWithFormats) {
    const auto listing = AudioDeviceManager::listPlaybackDevices(true, true);
    ASSERT_TRUE(listing.error.empty()) << listing.error;
    ASSERT_FALSE(listing.devices.empty());
    EXPECT_EQ(listing.backend, "Null");
    const AudioDeviceInfo& d = listing.devices.front();
    EXPECT_FALSE(d.name.empty());
    EXPECT_EQ(AudioDeviceManager::findById(listing, d.id), &d);
    EXPECT_NE(AudioDeviceManager::defaultDevice(listing), nullptr);
}

TEST(AudioDeviceManagerTest, UnknownIdsAreNotFound) {
    const auto listing = AudioDeviceManager::listPlaybackDevices(false, true);
    EXPECT_EQ(AudioDeviceManager::findById(listing, "deadbeef"), nullptr);
}

TEST(AudioDeviceManagerTest, DescribesFormatsReadably) {
    EXPECT_EQ(AudioDeviceManager::describeFormat(48000, 2), "48 kHz \u00B7 Stereo");
    EXPECT_EQ(AudioDeviceManager::describeFormat(44100, 2), "44.1 kHz \u00B7 Stereo");
    EXPECT_EQ(AudioDeviceManager::describeFormat(96000, 1), "96 kHz \u00B7 Mono");
    EXPECT_EQ(AudioDeviceManager::describeFormat(48000, 6), "48 kHz \u00B7 6 channels");
}

TEST(AudioOutputTest, OpensANegotiatedRouteAndConsumesTheQueue) {
    RingBuffer<float> queue(48000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    const AudioRouteInfo r = out.route();
    EXPECT_TRUE(r.open);
    EXPECT_EQ(r.backend, "Null");
    EXPECT_EQ(r.requestedSampleRate, 48000);
    EXPECT_EQ(r.requestedChannels, 2);
    EXPECT_GT(r.sampleRate, 0);
    EXPECT_GT(r.bufferMs, 0.0);

    std::vector<float> audio(2 * 4800, 0.1f);
    queue.pushMany(audio.data(), audio.size());
    EXPECT_TRUE(waitUntil([&] { return queue.empty(); }));
    out.stop();
}

TEST(AudioOutputTest, PausingKeepsTheQueueAndResumingDrainsIt) {
    RingBuffer<float> queue(48000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    out.setPaused(true);
    std::vector<float> audio(2 * 2400, 0.1f);
    queue.pushMany(audio.data(), audio.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    EXPECT_EQ(queue.size(), audio.size());
    out.setPaused(false);
    EXPECT_TRUE(waitUntil([&] { return queue.empty(); }));
    out.stop();
}

TEST(AudioOutputTest, DiscardBufferedEmptiesTheQueue) {
    RingBuffer<float> queue(96000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    out.setPaused(true);
    std::vector<float> audio(2 * 20000, 0.1f);
    queue.pushMany(audio.data(), audio.size());
    out.discardBuffered();
    EXPECT_TRUE(queue.empty());
    out.stop();
}

TEST(AudioOutputTest, ARestartReusesTheOpenedDevice) {
    RingBuffer<float> queue(48000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    const auto first = std::chrono::steady_clock::now();
    out.stop();
    EXPECT_TRUE(out.route().open);  // parked, not released
    const auto begin = std::chrono::steady_clock::now();
    ASSERT_TRUE(out.start(queue, 48000, 2));
    const double restartMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    EXPECT_LT(restartMs, 500.0);
    (void)first;
    out.stop();
    out.close();
    EXPECT_FALSE(out.route().open);
}

TEST(AudioOutputTest, SwitchingToAnotherDeviceKeepsPlaying) {
    RingBuffer<float> queue(96000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    const auto listing = AudioDeviceManager::listPlaybackDevices(false, true);
    ASSERT_FALSE(listing.devices.empty());
    EXPECT_TRUE(out.selectDevice(listing.devices.front().id));
    EXPECT_TRUE(out.route().open);
    EXPECT_EQ(out.route().deviceId, listing.devices.front().id);
    std::vector<float> audio(2 * 2400, 0.1f);
    queue.pushMany(audio.data(), audio.size());
    EXPECT_TRUE(waitUntil([&] { return queue.empty(); }));
    out.stop();
}

TEST(AudioOutputTest, ABadDeviceIdFailsAndKeepsTheWorkingRoute) {
    RingBuffer<float> queue(48000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    EXPECT_FALSE(out.selectDevice("zz-not-hex"));
    EXPECT_TRUE(out.route().open);
    EXPECT_FALSE(out.route().lastError.empty());
    out.stop();
}

TEST(AudioOutputTest, StarvationIsCountedOnlyWhileStreaming) {
    RingBuffer<float> queue(48000);
    AudioOutput out;
    out.useNullBackendForTesting(true);
    ASSERT_TRUE(out.start(queue, 48000, 2));
    std::vector<float> audio(2 * 480, 0.1f);
    queue.pushMany(audio.data(), audio.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(150));  // drained; not streaming: no underrun
    EXPECT_EQ(out.route().underruns, 0u);
    out.setStreaming(true);
    queue.pushMany(audio.data(), audio.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(150));  // drained while the engine is "producing": underrun
    EXPECT_GT(out.route().underruns, 0u);
    out.stop();
}
