#include "Lyric/core/AnalysisPool.hpp"

#include <algorithm>

namespace lyric::core {

std::size_t AnalysisPool::defaultWorkers() {
    const std::size_t hw = std::max<std::size_t>(1, std::thread::hardware_concurrency());
    return std::clamp<std::size_t>(hw / 2, 1, 2);
}

AnalysisPool::AnalysisPool(std::size_t workers) {
    workers = std::max<std::size_t>(1, workers);
    for (std::size_t i = 0; i < workers; ++i) {
        threads_.emplace_back([this] { run(); });
    }
}

AnalysisPool::~AnalysisPool() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        queue_.clear();
    }
    wake_.notify_all();
    for (std::thread& t : threads_) {
        t.join();
    }
}

void AnalysisPool::submit(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            return;
        }
        queue_.push_back(std::move(task));
    }
    wake_.notify_one();
}

std::size_t AnalysisPool::pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

std::size_t AnalysisPool::peakConcurrency() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return peak_;
}

void AnalysisPool::run() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) {
                return;
            }
            task = std::move(queue_.front());
            queue_.pop_front();
            ++running_;
            peak_ = std::max(peak_, running_);
        }
        task();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            --running_;
        }
    }
}

}  // namespace lyric::core
