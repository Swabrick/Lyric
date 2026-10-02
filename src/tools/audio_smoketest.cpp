// TEMPORARY: this version has numbered [N] checkpoint prints added while
// we track down a silent-crash bug. Once it's fixed, these get removed and
// it goes back to being clean.

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioOutput.hpp"
#include "Lyric/core/RingBuffer.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

using namespace lyric::core;

int main(int argc, char* argv[]) {
    std::cout << "[1] entered main\n" << std::flush;

    if (argc < 2) {
        std::cerr << "Usage: lyric_audio_smoketest <path-to-audio-file>\n";
        return 1;
    }

    const std::string path = argv[1];
    std::cout << "[2] path argument = " << path << "\n" << std::flush;

    RingBuffer<float> buffer(48000 * 2 * 2);
    std::cout << "[3] ring buffer allocated\n" << std::flush;

    AudioDecoder decoder;
    std::cout << "[4] AudioDecoder constructed\n" << std::flush;

    AudioDecoder::StreamInfo info;
    std::atomic<bool> decodeFailed{false};

    std::thread decodeThread([&]() {
        std::cout << "[5] decode thread started\n" << std::flush;
        bool ok = decoder.decode(path, info, [&](const float* samples, int sampleCount) {
            const int total = sampleCount * info.channelCount;
            for (int i = 0; i < total; ++i) {
                while (!buffer.push(samples[i])) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        });
        std::cout << "[6] decode() returned " << (ok ? "true" : "false") << "\n" << std::flush;
        if (!ok) {
            decodeFailed = true;
        }
    });

    std::cout << "[7] waiting for stream info...\n" << std::flush;
    while (info.sampleRate == 0 && !decodeFailed) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::cout << "[8] stream info ready (or decode failed)\n" << std::flush;

    if (decodeFailed) {
        std::cout << "[9] decode failed - joining thread and exiting\n" << std::flush;
        decodeThread.join();
        return 1;
    }

    std::cout << "[10] Decoding: " << path << "\n"
              << "     Sample rate: " << info.sampleRate << " Hz\n"
              << "     Channels:    " << info.channelCount << "\n"
              << "     Duration:    " << info.durationSeconds << " s\n"
              << std::flush;

    AudioOutput output;
    std::cout << "[11] AudioOutput constructed, starting device...\n" << std::flush;
    if (!output.start(buffer, info.sampleRate, info.channelCount)) {
        std::cout << "[12] AudioOutput::start() failed\n" << std::flush;
        decodeThread.join();
        return 1;
    }
    std::cout << "[13] AudioOutput started - you should hear audio now\n" << std::flush;

    decodeThread.join();
    std::cout << "[14] decode thread joined, draining buffer...\n" << std::flush;

    const auto drainStart = std::chrono::steady_clock::now();
    while (!buffer.empty() &&
           std::chrono::steady_clock::now() - drainStart < std::chrono::seconds(5)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    output.stop();
    std::cout << "[15] Done.\n" << std::flush;
    return 0;
}
