#include "Lyric/core/TrackAnalysisCache.hpp"

#include <atomic>
#include <future>
#include <map>
#include <mutex>
#include <thread>

namespace lyric::core {

struct TrackAnalysisCache::Impl {
    using Result = std::optional<TrackAnalysis>;

    mutable std::mutex mutex;
    std::map<std::string, std::shared_future<Result>> entries;

    // Shared with every worker so the destructor can ask them all to stop.
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);

    ~Impl() {
        cancel->store(true);
        // `entries` is destroyed next; each std::async future blocks until
        // its worker has noticed the flag and returned.
    }
};

TrackAnalysisCache::TrackAnalysisCache() : impl_(std::make_unique<Impl>()) {}

TrackAnalysisCache::~TrackAnalysisCache() = default;

void TrackAnalysisCache::request(const std::string& path) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->entries.count(path) != 0) {
        return;
    }
    std::shared_ptr<std::atomic<bool>> cancel = impl_->cancel;
    impl_->entries.emplace(
        path, std::async(std::launch::async, [path, cancel]() {
                  return analyzeFile(path, [cancel]() { return !cancel->load(); });
              }).share());
}

TrackAnalysisCache::State TrackAnalysisCache::state(const std::string& path) const {
    std::shared_future<Impl::Result> future;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        const auto it = impl_->entries.find(path);
        if (it == impl_->entries.end()) {
            return State::NotRequested;
        }
        future = it->second;
    }
    if (future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return State::Pending;
    }
    return future.get().has_value() ? State::Ready : State::Failed;
}

std::optional<TrackAnalysis> TrackAnalysisCache::get(const std::string& path) const {
    std::shared_future<Impl::Result> future;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        const auto it = impl_->entries.find(path);
        if (it == impl_->entries.end()) {
            return std::nullopt;
        }
        future = it->second;
    }
    if (future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return std::nullopt;
    }
    return future.get();
}

TrackAnalysisCache::State TrackAnalysisCache::waitFor(const std::string& path,
                                                      std::chrono::milliseconds timeout,
                                                      const std::function<bool()>& shouldAbort) const {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        const State current = state(path);
        if (current != State::Pending) {
            return current;
        }
        if ((shouldAbort && shouldAbort()) || std::chrono::steady_clock::now() >= deadline) {
            return current;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

} // namespace lyric::core
