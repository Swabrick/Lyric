#include "Lyric/core/PluginLoader.hpp"
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

using lyric::core::loadPlugin;
using lyric::core::PluginAudioFilter;

// The two paths are injected by tests/CMakeLists.txt (they point at the
// freshly built example plugins).
TEST(PluginLoaderTest, LoadsAValidPluginAndReadsItsDescriptor) {
    const auto result = loadPlugin(LYRIC_TEST_PLUGIN_PATH);
    ASSERT_TRUE(result) << result.error;
    EXPECT_EQ(result.plugin->name(), "Test Gain");
    EXPECT_EQ(result.plugin->type(), LYRIC_PLUGIN_TYPE_AUDIO_FILTER);
    EXPECT_EQ(result.plugin->descriptor().api_version, LYRIC_PLUGIN_API_VERSION);
    EXPECT_TRUE(result.error.empty());
}

TEST(PluginLoaderTest, AudioFilterPluginProcessesSamplesInPlace) {
    const auto result = loadPlugin(LYRIC_TEST_PLUGIN_PATH);
    ASSERT_TRUE(result) << result.error;

    auto filter = PluginAudioFilter::create(result.plugin, 48000, 2);
    ASSERT_NE(filter, nullptr);

    std::vector<float> samples = {1.0f, -1.0f, 0.5f, -0.5f, 0.25f, 0.0f};  // 3 stereo frames
    filter->process(samples.data(), 3);
    EXPECT_FLOAT_EQ(samples[0], 0.5f);
    EXPECT_FLOAT_EQ(samples[1], -0.5f);
    EXPECT_FLOAT_EQ(samples[2], 0.25f);
    EXPECT_FLOAT_EQ(samples[3], -0.25f);
    EXPECT_FLOAT_EQ(samples[4], 0.125f);
    EXPECT_FLOAT_EQ(samples[5], 0.0f);
}

TEST(PluginLoaderTest, FilterInstancesKeepTheLibraryAliveAndAreIndependent) {
    std::unique_ptr<PluginAudioFilter> first;
    std::unique_ptr<PluginAudioFilter> second;
    {
        const auto result = loadPlugin(LYRIC_TEST_PLUGIN_PATH);
        ASSERT_TRUE(result) << result.error;
        first = PluginAudioFilter::create(result.plugin, 44100, 1);
        second = PluginAudioFilter::create(result.plugin, 44100, 1);
    }  // `result` (our own handle on the plugin) is gone; the filters still hold it

    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    float a = 1.0f;
    float b = 0.8f;
    first->process(&a, 1);
    second->process(&b, 1);
    EXPECT_FLOAT_EQ(a, 0.5f);
    EXPECT_FLOAT_EQ(b, 0.4f);

    first.reset();   // destroys one instance...
    float c = 1.0f;
    second->process(&c, 1);   // ...the other still works
    EXPECT_FLOAT_EQ(c, 0.5f);
}

TEST(PluginLoaderTest, RejectsAPluginWithTheWrongApiVersion) {
    const auto result = loadPlugin(LYRIC_TEST_PLUGIN_BAD_VERSION_PATH);
    EXPECT_FALSE(result);
    EXPECT_EQ(result.plugin, nullptr);
    // Must be the version check itself - not "file not found" or a load error
    // that merely mentions the path.
    EXPECT_NE(result.error.find("API version"), std::string::npos) << result.error;
}

TEST(PluginLoaderTest, ReportsAMissingFile) {
    const auto result = loadPlugin("definitely/not/a/real/plugin.dll");
    EXPECT_FALSE(result);
    EXPECT_NE(result.error.find("not found"), std::string::npos) << result.error;
}

TEST(PluginLoaderTest, ReportsAFileThatIsNotALibrary) {
    const auto result = loadPlugin(LYRIC_TEST_NOT_A_PLUGIN_PATH);
    EXPECT_FALSE(result);
    EXPECT_FALSE(result.error.empty());
}

TEST(PluginLoaderTest, CannotCreateAFilterOutOfNothing) {
    EXPECT_EQ(PluginAudioFilter::create(nullptr, 48000, 2), nullptr);
}

TEST(PluginLoaderTest, PluginRefusesAnInvalidChannelCount) {
    const auto result = loadPlugin(LYRIC_TEST_PLUGIN_PATH);
    ASSERT_TRUE(result) << result.error;
    EXPECT_EQ(PluginAudioFilter::create(result.plugin, 48000, 0), nullptr);
}
