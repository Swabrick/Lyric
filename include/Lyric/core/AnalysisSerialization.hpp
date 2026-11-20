#pragma once

#include "Lyric/core/TrackAnalyzer.hpp"

#include <optional>
#include <string>

namespace lyric::core {

/// Version of what a stored analysis contains and how it was measured. Raise it whenever the analyser changes in
/// a way that makes old stored results wrong; stored records of another version are ignored and measured again.
constexpr int kAnalysisStoreVersion = 5;

/// One analysis as a single line of text (no newlines or '|'), compact enough to keep for a whole library: the
/// lead-vocal and percussion timelines are stored at 0.4 s and 4 bits per value (about 2 KB for a four minute song).
std::string serializeAnalysis(const TrackAnalysis& analysis);

/// The inverse. The timelines come back at the stored precision; empty for a malformed line.
std::optional<TrackAnalysis> parseAnalysis(const std::string& text);

}  // namespace lyric::core
