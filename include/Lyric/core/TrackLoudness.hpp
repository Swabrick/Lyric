#pragma once

#include "Lyric/core/LoudnessNormalizer.hpp"
#include "Lyric/core/TrackAnalyzer.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lyric::core {

/// Measures one file's loudness (ITU-R BS.1770 integrated LUFS, EBU loudness range, sample and true peak) in a
/// single decode pass, with none of the tempo / key work of a full analysis. Empty for streams and unreadable
/// files, and when cancelled.
std::optional<TrackLoudnessInfo> analyzeFileLoudness(const std::string& path,
                                                     const std::function<bool()>& shouldContinue = [] { return true; });

/// The loudness part of a full analysis.
TrackLoudnessInfo loudnessInfoFrom(const TrackAnalysis& analysis);

/// Loudness measurements by file, measured in the background and REMEMBERED ACROSS RUNS: a stored value is
/// reused only while the file's size and modification time are unchanged and the analysis version matches, so a
/// replaced file is measured again and the first play of a known song needs no analysis at all.
class LoudnessCache {
public:
    enum class State { NotRequested, Pending, Ready, Failed };

    LoudnessCache();
    ~LoudnessCache();

    LoudnessCache(const LoudnessCache&) = delete;
    LoudnessCache& operator=(const LoudnessCache&) = delete;

    /// Loads earlier results from `file` and appends new ones to it. Call before the first request.
    void setStoreFile(const std::string& file);

    /// Starts measuring `path` unless it is known or already running. Returns at once.
    void request(const std::string& path);
    State state(const std::string& path) const;
    std::optional<TrackLoudnessInfo> get(const std::string& path) const;
    State waitFor(const std::string& path, std::chrono::milliseconds timeout,
                  const std::function<bool()>& shouldAbort = {}) const;

    /// Records a measurement obtained elsewhere (a full track analysis).
    void insert(const std::string& path, const TrackLoudnessInfo& info);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lyric::core
