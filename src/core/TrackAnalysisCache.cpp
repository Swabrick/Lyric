#include "Lyric/core/TrackAnalysisCache.hpp"

#include "Lyric/core/AnalysisSerialization.hpp"
#include "Lyric/core/AudioDecoder.hpp"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <thread>

namespace lyric::core {

struct TrackAnalysisCache::Impl {
    using Result = std::optional<TrackAnalysis>;

    mutable std::mutex mutex;

    // The permanent store. Declared BEFORE `entries`, which is destroyed first: its workers still use these.
    struct Stored {
        std::uintmax_t size = 0;
        long long mtime = 0;
        TrackAnalysis analysis;
    };
    std::string storeFile;
    std::map<std::string, Stored> stored;

    std::map<std::string, std::shared_future<Result>> entries;

    static bool identityOf(const std::string& path, std::uintmax_t& size, long long& mtime) {
        std::error_code ec;
        const std::filesystem::path p(path);
        size = std::filesystem::file_size(p, ec);
        if (ec) return false;
        const auto t = std::filesystem::last_write_time(p, ec);
        if (ec) return false;
        mtime = static_cast<long long>(t.time_since_epoch().count());
        return true;
    }

    void remember(const std::string& path, std::uintmax_t size, long long mtime, const TrackAnalysis& a) {
        std::lock_guard<std::mutex> lock(mutex);
        stored[path] = Stored{size, mtime, a};
        if (storeFile.empty()) return;
        std::ofstream out(storeFile, std::ios::app);
        if (out) {
            out << 'A' << kAnalysisStoreVersion << '|' << size << '|' << mtime << '|' << serializeAnalysis(a) << '|' << path << '\n';
        }
    }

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

void TrackAnalysisCache::setStoreFile(const std::string& file) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->storeFile = file;
    std::ifstream in(file);
    std::string line;
    const std::string wanted = "A" + std::to_string(kAnalysisStoreVersion);
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // A<version>|size|mtime|<analysis>|path  (the path may contain '|': it is everything after the 4th bar)
        std::size_t bars[4];
        std::size_t from = 0;
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) {
            bars[i] = line.find('|', from);
            ok = bars[i] != std::string::npos;
            from = ok ? bars[i] + 1 : from;
        }
        if (!ok || line.compare(0, bars[0], wanted) != 0) continue;   // malformed, or another analysis version
        auto analysis = parseAnalysis(line.substr(bars[2] + 1, bars[3] - bars[2] - 1));
        if (!analysis) continue;
        Impl::Stored s;
        s.size = static_cast<std::uintmax_t>(std::strtoull(line.substr(bars[0] + 1, bars[1] - bars[0] - 1).c_str(), nullptr, 10));
        s.mtime = std::strtoll(line.substr(bars[1] + 1, bars[2] - bars[1] - 1).c_str(), nullptr, 10);
        s.analysis = std::move(*analysis);
        impl_->stored[line.substr(bars[3] + 1)] = std::move(s);   // later lines replace earlier ones
    }
}

void TrackAnalysisCache::request(const std::string& path) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->entries.count(path) != 0) {
        return;
    }
    std::uintmax_t size = 0;
    long long mtime = 0;
    const bool haveIdentity = !AudioDecoder::isRemote(path) && Impl::identityOf(path, size, mtime);
    if (haveIdentity) {
        if (const auto it = impl_->stored.find(path); it != impl_->stored.end() && it->second.size == size && it->second.mtime == mtime) {
            std::promise<Impl::Result> known;
            known.set_value(it->second.analysis);
            impl_->entries.emplace(path, known.get_future().share());
            return;
        }
    }
    Impl* impl = impl_.get();
    std::shared_ptr<std::atomic<bool>> cancel = impl_->cancel;
    impl_->entries.emplace(
        path, std::async(std::launch::async, [impl, path, cancel, haveIdentity, size, mtime]() {
                  auto result = analyzeFile(path, [cancel]() { return !cancel->load(); });
                  if (result && haveIdentity) {
                      impl->remember(path, size, mtime, *result);
                  }
                  return result;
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
