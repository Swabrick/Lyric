// Command-line smoke test for Module 1's AudioEngine.
//
//   lyric_audio_smoketest [options] <file1> [file2] [file3] ...
//
// Options:
//   --smart              analyse tracks and plan each transition (loudness
//                        matching, beat-synced fades, key-aware length)
//   --fade <seconds>     preferred crossfade length (default 3)
//   --start-offset <s>   begin the first track this many seconds in, so a
//                        transition can be heard without waiting through a
//                        whole song (use about: track length - 45)
//   --plan               print the analysis and the planned transitions for
//                        the files, WITHOUT playing anything
//
// This is throwaway/development code - the real app drives AudioEngine
// through the UI instead of argv, once Module 5 exists.

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/TrackAnalyzer.hpp"
#include "Lyric/core/TransitionPlanner.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace lyric::core;

namespace {

void printAnalysis(const std::string& path, const TrackAnalysis& a) {
    std::cout << path << "\n";
    std::cout << "  length   : " << std::fixed << std::setprecision(1) << a.durationSeconds << " s\n";
    if (a.loudnessLufs) {
        std::cout << "  loudness : " << std::setprecision(1) << *a.loudnessLufs << " LUFS (peak "
                  << std::setprecision(2) << a.peak << ")\n";
    } else {
        std::cout << "  loudness : silent\n";
    }
    if (a.bpm > 0.0) {
        std::cout << "  tempo    : " << std::setprecision(1) << a.bpm << " BPM (confidence "
                  << std::setprecision(2) << a.bpmConfidence << ")\n";
    } else {
        std::cout << "  tempo    : no steady beat found\n";
    }
    if (a.openingKey) {
        std::cout << "  opens in : " << a.openingKey->key.name() << " (" << a.openingKey->key.camelot()
                  << ", confidence " << std::setprecision(2) << a.openingKey->confidence << ")\n";
    }
    if (a.closingKey) {
        std::cout << "  ends in  : " << a.closingKey->key.name() << " (" << a.closingKey->key.camelot()
                  << ", confidence " << std::setprecision(2) << a.closingKey->confidence << ")\n";
    }
}

int runPlanOnly(const std::vector<std::string>& files, double fadeSeconds) {
    std::vector<TrackAnalysis> analyses;
    for (const std::string& file : files) {
        std::cout << "Analysing " << file << " ...\n";
        const auto a = analyzeFile(file);
        if (!a) {
            std::cerr << "Could not analyse '" << file << "'\n";
            return 1;
        }
        printAnalysis(file, *a);
        analyses.push_back(*a);
    }

    TransitionOptions options;
    options.preferredCrossfadeSeconds = fadeSeconds;
    for (std::size_t i = 0; i + 1 < analyses.size(); ++i) {
        const TransitionPlan plan = planTransition(analyses[i], analyses[i + 1], options);
        std::cout << "\nTransition " << (i + 1) << " -> " << (i + 2) << "\n";
        std::cout << "  " << plan.summary << "\n";
        std::cout << "  fade " << std::fixed << std::setprecision(2) << plan.crossfadeSeconds << " s, starting at "
                  << plan.crossfadeStartSeconds << " s of the outgoing track (it is "
                  << analyses[i].durationSeconds << " s long)\n";
        std::cout << "  next track entered at " << plan.incomingStartSeconds << " s\n";
        std::cout << "  gains: " << std::setprecision(1) << plan.outgoingGainDb << " dB -> " << plan.incomingGainDb
                  << " dB\n";
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    bool smart = false;
    bool planOnly = false;
    double fadeSeconds = 3.0;
    double startOffset = 0.0;
    std::vector<std::string> files;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--smart") {
            smart = true;
        } else if (arg == "--plan") {
            planOnly = true;
        } else if (arg == "--fade" && i + 1 < argc) {
            fadeSeconds = std::atof(argv[++i]);
        } else if (arg == "--start-offset" && i + 1 < argc) {
            startOffset = std::atof(argv[++i]);
        } else if (arg.rfind("--", 0) == 0) {
            std::cerr << "Unknown or incomplete option: " << arg << "\n";
            return 1;
        } else {
            files.push_back(arg);
        }
    }

    if (files.empty()) {
        std::cerr << "Usage: lyric_audio_smoketest [--smart] [--fade S] [--start-offset S] [--plan] <file1> [file2] ...\n";
        return 1;
    }

    if (planOnly) {
        return runPlanOnly(files, fadeSeconds);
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
        files[0], probeInfo,
        [&](const float*, int) { sawFirstBlock = true; },
        [&]() { return !sawFirstBlock; });

    if (probeInfo.sampleRate == 0) {
        std::cerr << "Could not read format info from '" << files[0] << "'\n";
        return 1;
    }

    std::cout << "Detected format from '" << files[0] << "': "
              << probeInfo.sampleRate << " Hz, " << probeInfo.channelCount << " channel(s)\n";

    AudioEngine engine;
    if (!engine.prepare(probeInfo.sampleRate, probeInfo.channelCount)) {
        std::cerr << "AudioEngine: prepare() failed\n";
        return 1;
    }

    engine.setCrossfadeDuration(fadeSeconds);
    engine.setFirstTrackStartOffset(startOffset);
    if (smart) {
        engine.setTransitionMode(TransitionMode::Smart);
    }
    engine.setTransitionLogger([](const std::string& line) { std::cout << "[engine] " << line << "\n"; });

    for (const std::string& file : files) {
        std::cout << "Queued: " << file << "\n";
        engine.enqueue(file);
    }

    std::cout << (smart ? "Smart transitions ON" : "Simple crossfades") << ", preferred fade " << fadeSeconds << " s\n";

    if (!engine.start()) {
        std::cerr << "AudioEngine: start() failed\n";
        return 1;
    }

    std::cout << "Playing... (waits up to 60 minutes, or until the queue finishes)\n";

    const auto maxWait = std::chrono::minutes(60);
    const auto waitStart = std::chrono::steady_clock::now();
    while (engine.isRunning() &&
           std::chrono::steady_clock::now() - waitStart < maxWait) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    engine.stop();
    std::cout << "Done.\n";
    return 0;
}
