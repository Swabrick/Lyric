// The real libmpv wrapper: a video that comes as two streams (picture and sound) gets its sound added as an
// extra audio track, and that extra track does not leak into the next, ordinary video. Runs headless
// (no window, no sound device). Skipped where libmpv cannot start.

#include "Lyric/video/MpvPlayer.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

using lyric::video::MpvPlayer;

namespace {

namespace fs = std::filesystem;

std::string writeTone(const std::string& name, double hz, double seconds) {
    const fs::path path = fs::temp_directory_path() / name;
    const auto samples = lyric::testing::makeSineSamples(hz, 0.4, 8000, seconds, 1);
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(samples, 8000, 1));
    return path.string();
}

int audioTracks(const MpvPlayer& player) {
    int n = 0;
    for (const auto& t : player.tracks()) n += t.type == "audio" ? 1 : 0;
    return n;
}

// Waits until the loaded file reports its tracks (or gives up).
template <class Done>
bool waitFor(MpvPlayer& player, Done done, double seconds = 8.0) {
    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < seconds) {
        player.processEvents();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

TEST(MpvStreamsTest, TheSoundStreamIsAddedAsAnExtraAudioTrackAndDoesNotLeakIntoTheNextVideo) {
    MpvPlayer player;
    player.setInitOption("vo", "null");
    player.setInitOption("ao", "null");
    player.setInitOption("hwdec", "no");
    if (!player.initialize(nullptr)) GTEST_SKIP() << "libmpv could not start here";

    const std::string picture = writeTone("lyric_mpv_streams_a.wav", 440.0, 40.0);  // stands in for the picture stream (long: it must not end while the test looks)
    const std::string sound = writeTone("lyric_mpv_streams_b.wav", 880.0, 40.0);

    ASSERT_TRUE(player.loadStreams(picture, sound, ""));
    ASSERT_TRUE(waitFor(player, [&] { return audioTracks(player) >= 2; })) << "the sound stream was not added";
    bool external = false;
    for (const auto& t : player.tracks()) external = external || (t.type == "audio" && t.external);
    EXPECT_TRUE(external);

    ASSERT_TRUE(player.loadFile(picture));
    ASSERT_TRUE(waitFor(player, [&] { return audioTracks(player) >= 1; }));
    // Give a late extra track the chance to show up before judging.
    waitFor(player, [&] { return audioTracks(player) >= 2; }, 1.5);  // (it must not: this waits the full time)
    EXPECT_EQ(audioTracks(player), 1) << "the extra sound of the previous video was still attached";
}

TEST(MpvStreamsTest, AStreamsLoadWithoutSoundIsJustTheVideo) {
    MpvPlayer player;
    player.setInitOption("vo", "null");
    player.setInitOption("ao", "null");
    player.setInitOption("hwdec", "no");
    if (!player.initialize(nullptr)) GTEST_SKIP() << "libmpv could not start here";
    const std::string only = writeTone("lyric_mpv_streams_c.wav", 440.0, 40.0);
    ASSERT_TRUE(player.loadStreams(only, "", ""));
    ASSERT_TRUE(waitFor(player, [&] { return audioTracks(player) >= 1; }));
    EXPECT_EQ(audioTracks(player), 1);
}

} // namespace
