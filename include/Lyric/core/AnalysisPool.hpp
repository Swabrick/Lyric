#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace lyric::core {

/// A small fixed set of worker threads for background song analysis. A long queue of songs is analysed a couple at a
/// time, in the order they were asked for, instead of every song getting its own thread at once (which, for a
/// hundred queued songs, starts a hundred decoders and starves everything else, including the audio).
class AnalysisPool {
public:
    explicit AnalysisPool(std::size_t workers = defaultWorkers());
    ~AnalysisPool();

    AnalysisPool(const AnalysisPool&) = delete;
    AnalysisPool& operator=(const AnalysisPool&) = delete;

    /// Half the processor threads, at least 1 and at most 2: analysis must never take the machine from playback.
    static std::size_t defaultWorkers();

    /// Queues a task; tasks start in the order submitted. Tasks still queued when the pool is destroyed are dropped.
    void submit(std::function<void()> task);

    std::size_t workers() const { return threads_.size(); }
    /// Tasks queued but not started.
    std::size_t pending() const;
    /// The most tasks that ever ran at the same moment (for tests).
    std::size_t peakConcurrency() const;

private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::size_t running_ = 0;
    std::size_t peak_ = 0;
    std::vector<std::thread> threads_;
};

}  // namespace lyric::core
