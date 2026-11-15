#pragma once

#include "Lyric/core/TrackAnalyzer.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lyric::core {

/// Analyses tracks on background threads and remembers the results, so the
/// playback engine can start analysing the NEXT track while the current one
/// plays and have the answer ready by the time the transition is planned.
///
/// All methods are thread-safe. Destroying the cache cancels any analysis
/// still running and waits for it to stop (promptly - the decoder checks
/// for cancellation constantly).
class TrackAnalysisCache {
public:
    enum class State {
        NotRequested,
        Pending,   ///< analysis is running
        Ready,     ///< finished; get() returns the result
        Failed,    ///< couldn't be decoded/analysed
    };

    TrackAnalysisCache();
    ~TrackAnalysisCache();

    TrackAnalysisCache(const TrackAnalysisCache&) = delete;
    TrackAnalysisCache& operator=(const TrackAnalysisCache&) = delete;

    /// Starts analysing `path` in the background, unless it has already
    /// been requested (calling this repeatedly is free).
    /// Makes analyses PERMANENT: earlier results are loaded from `file`, and new ones are appended to it. A stored
    /// analysis is reused only while the file's size and modification time are unchanged and the stored version
    /// matches kAnalysisStoreVersion, so the second time a song plays (even in another session) it needs no
    /// analysis at all. Call before the first request().
    void setStoreFile(const std::string& file);

    void request(const std::string& path);

    State state(const std::string& path) const;

    /// The result, or std::nullopt unless state() is Ready.
    std::optional<TrackAnalysis> get(const std::string& path) const;

    /// Blocks until `path` is Ready or Failed, `timeout` elapses, or
    /// `shouldAbort` (if given) returns true. Returns the state at that
    /// moment. Does not start the analysis - call request() first.
    State waitFor(const std::string& path, std::chrono::milliseconds timeout,
                  const std::function<bool()>& shouldAbort = {}) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lyric::core
