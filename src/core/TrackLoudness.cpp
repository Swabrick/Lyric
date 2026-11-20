#include "Lyric/core/TrackLoudness.hpp"

#include "Lyric/core/AnalysisPool.hpp"
#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/LoudnessMeter.hpp"
#include "Lyric/core/TruePeak.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

namespace lyric::core {

std::optional<TrackLoudnessInfo> analyzeFileLoudness(const std::string& path, const std::function<bool()>& shouldContinue) {
    if (AudioDecoder::isRemote(path)) {
        return std::nullopt;  // a streamed song is not fetched a second time just to measure it
    }
    AudioDecoder decoder;
    AudioDecoder::StreamInfo info;
    std::unique_ptr<LoudnessMeter> meter;
    std::unique_ptr<TruePeakMeter> peaks;
    std::size_t frames = 0;
    bool cancelled = false;

    const bool ok = decoder.decode(
        path, info,
        [&](const float* samples, int count) {
            if (!meter) {
                meter = std::make_unique<LoudnessMeter>(info.sampleRate, info.channelCount);
                peaks = std::make_unique<TruePeakMeter>(info.channelCount);
            }
            meter->process(samples, static_cast<std::size_t>(count));
            peaks->process(samples, static_cast<std::size_t>(count));
            frames += static_cast<std::size_t>(count);
        },
        [&]() {
            if (shouldContinue && !shouldContinue()) {
                cancelled = true;
                return false;
            }
            return true;
        });
    if (cancelled || !ok || !meter) {
        return std::nullopt;
    }
    peaks->finish();
    TrackLoudnessInfo out;
    out.integratedLufs = meter->integratedLoudness();
    out.loudnessRangeLu = meter->loudnessRange();
    out.samplePeak = peaks->samplePeak();
    out.truePeak = peaks->truePeak();
    out.durationSeconds = info.sampleRate > 0 ? static_cast<double>(frames) / info.sampleRate : 0.0;
    out.complete = true;
    return out;
}

TrackLoudnessInfo loudnessInfoFrom(const TrackAnalysis& a) {
    TrackLoudnessInfo out;
    out.integratedLufs = a.loudnessLufs;
    out.loudnessRangeLu = a.loudnessRangeLu;
    out.samplePeak = a.peak;
    out.truePeak = std::max(a.truePeak, a.peak);
    out.durationSeconds = a.durationSeconds;
    out.complete = true;
    return out;
}

namespace {

struct FileIdentity {
    std::uintmax_t size = 0;
    long long mtime = 0;
    bool valid = false;
};

FileIdentity identityOf(const std::string& path) {
    FileIdentity id;
    std::error_code ec;
    const std::filesystem::path p(path);
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) {
        return id;
    }
    const auto time = std::filesystem::last_write_time(p, ec);
    if (ec) {
        return id;
    }
    id.size = size;
    id.mtime = static_cast<long long>(time.time_since_epoch().count());
    id.valid = true;
    return id;
}

struct Stored {
    FileIdentity identity;
    TrackLoudnessInfo info;
};

std::string fmt(const std::optional<double>& v) {
    if (!v) return "-";
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.4f", *v);
    return buf;
}

}  // namespace

struct LoudnessCache::Impl {
    using Result = std::optional<TrackLoudnessInfo>;

    mutable std::mutex mutex;
    std::string storeFile;
    std::map<std::string, Stored> stored;
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
    std::map<std::string, std::shared_future<Result>> entries;

    // Measuring runs on a couple of worker threads (see AnalysisPool). Declared LAST so it is destroyed FIRST: that
    // waits for the running measurements, which still use the members above.
    AnalysisPool pool;

    ~Impl() { cancel->store(true); }

    void remember(const std::string& path, const FileIdentity& id, const TrackLoudnessInfo& info) {
        std::lock_guard<std::mutex> lock(mutex);
        stored[path] = Stored{id, info};
        if (storeFile.empty() || !id.valid) {
            return;
        }
        std::ofstream out(storeFile, std::ios::app);
        if (out) {
            out << 'L' << info.analysisVersion << '|' << id.size << '|' << id.mtime << '|' << fmt(info.integratedLufs)
                << '|' << fmt(info.loudnessRangeLu) << '|' << info.samplePeak << '|' << info.truePeak << '|'
                << info.durationSeconds << '|' << path << '\n';
        }
    }
};

LoudnessCache::LoudnessCache() : impl_(std::make_unique<Impl>()) {}
LoudnessCache::~LoudnessCache() = default;

void LoudnessCache::setStoreFile(const std::string& file) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->storeFile = file;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::vector<std::string> parts;
        std::size_t start = 0;
        for (int i = 0; i < 8; ++i) {
            const std::size_t bar = line.find('|', start);
            if (bar == std::string::npos) {
                break;
            }
            parts.push_back(line.substr(start, bar - start));
            start = bar + 1;
        }
        if (parts.size() != 8 || parts[0] != "L" + std::to_string(kLoudnessAnalysisVersion)) {
            continue;  // a malformed line, or one written by another analysis version
        }
        Stored s;
        s.identity.size = static_cast<std::uintmax_t>(std::strtoull(parts[1].c_str(), nullptr, 10));
        s.identity.mtime = std::strtoll(parts[2].c_str(), nullptr, 10);
        s.identity.valid = true;
        if (parts[3] != "-") s.info.integratedLufs = std::strtod(parts[3].c_str(), nullptr);
        if (parts[4] != "-") s.info.loudnessRangeLu = std::strtod(parts[4].c_str(), nullptr);
        s.info.samplePeak = std::strtod(parts[5].c_str(), nullptr);
        s.info.truePeak = std::strtod(parts[6].c_str(), nullptr);
        s.info.durationSeconds = std::strtod(parts[7].c_str(), nullptr);
        s.info.complete = true;
        impl_->stored[line.substr(start)] = s;  // later lines replace earlier ones
    }
}

void LoudnessCache::request(const std::string& path) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->entries.count(path) != 0) {
        return;
    }
    if (AudioDecoder::isRemote(path)) {
        std::promise<Impl::Result> none;
        none.set_value(std::nullopt);
        impl_->entries.emplace(path, none.get_future().share());
        return;
    }
    const FileIdentity id = identityOf(path);
    if (const auto it = impl_->stored.find(path); it != impl_->stored.end() && id.valid &&
                                                  it->second.identity.size == id.size &&
                                                  it->second.identity.mtime == id.mtime) {
        std::promise<Impl::Result> known;
        known.set_value(it->second.info);
        impl_->entries.emplace(path, known.get_future().share());
        return;
    }
    Impl* impl = impl_.get();
    std::shared_ptr<std::atomic<bool>> cancel = impl_->cancel;
    auto promise = std::make_shared<std::promise<Impl::Result>>();
    impl_->entries.emplace(path, promise->get_future().share());
    impl_->pool.submit([impl, path, id, cancel, promise]() {
        Impl::Result info;
        if (!cancel->load()) {
            info = analyzeFileLoudness(path, [cancel]() { return !cancel->load(); });
        }
        if (info) {
            impl->remember(path, id, *info);
        }
        promise->set_value(std::move(info));
    });
}

LoudnessCache::State LoudnessCache::state(const std::string& path) const {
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

std::optional<TrackLoudnessInfo> LoudnessCache::get(const std::string& path) const {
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

LoudnessCache::State LoudnessCache::waitFor(const std::string& path, std::chrono::milliseconds timeout,
                                            const std::function<bool()>& shouldAbort) const {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        const State now = state(path);
        if (now != State::Pending) {
            return now;
        }
        if ((shouldAbort && shouldAbort()) || std::chrono::steady_clock::now() >= deadline) {
            return now;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void LoudnessCache::insert(const std::string& path, const TrackLoudnessInfo& info) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->entries.count(path) != 0 || AudioDecoder::isRemote(path)) {
        return;
    }
    std::promise<Impl::Result> done;
    done.set_value(info);
    impl_->entries.emplace(path, done.get_future().share());
}

}  // namespace lyric::core
