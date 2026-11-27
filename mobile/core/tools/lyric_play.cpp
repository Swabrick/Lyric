// Plays one audio file through the real Lyric engine and prints health numbers.
// Usage: lyric_play <file> [seconds]
#include "Lyric/core/AudioEngine.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: lyric_play <file> [seconds]\n");
        return 2;
    }
    const double limitSeconds = argc > 2 ? std::atof(argv[2]) : 0.0;

    lyric::core::AudioEngine engine;
    if (!engine.prepare(48000.0, 2)) {
        std::fprintf(stderr, "prepare failed\n");
        return 1;
    }
    engine.enqueue(argv[1]);
    if (!engine.start()) {
        std::fprintf(stderr, "start failed\n");
        return 1;
    }

    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning()) {
        const auto snap = engine.snapshot();
        const auto tel = engine.telemetry();
        std::printf("state=%d pos=%.1f/%.1f starvations=%llu deviceBuf=%.1fms latency=%.1fms\n",
                    static_cast<int>(snap.state), snap.positionSeconds, snap.durationSeconds,
                    static_cast<unsigned long long>(tel.engineStarvations), tel.deviceBufferMs,
                    tel.estimatedLatencyMs);
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        if (limitSeconds > 0.0 && elapsed >= limitSeconds) {
            break;
        }
    }
    engine.stop();
    std::printf("done\n");
    return 0;
}
