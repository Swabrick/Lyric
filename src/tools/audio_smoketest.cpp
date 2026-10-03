// Command-line smoke test for Module 1's AudioEngine: plays one or more
// audio files back to back through the full pipeline (decode -> EQ ->
// BS2B -> output). Pass multiple files to hear sequential queue playback.
//
// This is throwaway/development code - the real app drives AudioEngine
// through the UI instead of argv, once Module 5 exists.

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioEngine.hpp"

#include <chrono>
#include <iostream>
#include <thread>

using namespace lyric::core;

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: lyric_audio_smoketest <file1> [file2] [file3] ...\n";
        return 1;
    }

    // AudioEngine needs a sample rate/channel count up front (prepare()),
    // but we don't want to hardcode one and risk wrong-speed playback if
    // a test file doesn't match. Instead, probe the FIRST file just long
    // enough to learn its format, using the same cancellation hook
    // AudioEngine itself uses to support stop() - stop reading as soon as
    // the first decoded block arrives, we only need the header info.
    AudioDecoder probeDecoder;
    AudioDecoder::StreamInfo probeInfo;
    bool sawFirstBlock = false;

    probeDecoder.decode(
        argv[1], probeInfo,
        [&](const float*, int) { sawFirstBlock = true; },
        [&]() { return !sawFirstBlock; });

    if (probeInfo.sampleRate == 0) {
        std::cerr << "Could not read format info from '" << argv[1] << "'\n";
        return 1;
    }

    std::cout << "Detected format from '" << argv[1] << "': "
              << probeInfo.sampleRate << " Hz, " << probeInfo.channelCount << " channel(s)\n";

    AudioEngine engine;
    if (!engine.prepare(probeInfo.sampleRate, probeInfo.channelCount)) {
        std::cerr << "AudioEngine: prepare() failed\n";
        return 1;
    }

    for (int i = 1; i < argc; ++i) {
        std::cout << "Queued: " << argv[i] << "\n";
        engine.enqueue(argv[i]);
    }

    if (!engine.start()) {
        std::cerr << "AudioEngine: start() failed\n";
        return 1;
    }

    std::cout << "Playing... (waits up to 5 minutes, or until the queue finishes)\n";

    const auto maxWait = std::chrono::minutes(5);
    const auto waitStart = std::chrono::steady_clock::now();
    while (engine.isRunning() &&
           std::chrono::steady_clock::now() - waitStart < maxWait) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    engine.stop();
    std::cout << "Done.\n";
    return 0;
}
