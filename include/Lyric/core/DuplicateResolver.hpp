#pragma once

#include "Lyric/core/PulseConfig.hpp"
#include "Lyric/core/RecordingIdentity.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace lyric::core {

enum class MatchLevel { None, Low, Medium, High };

struct MatchResult {
    MatchLevel level = MatchLevel::None;
    double confidence = 0.0;      ///< 0..1: how sure it is that both are the same recording
    std::string reason;           ///< a short code: "isrc", "same-recording", "close-title", "different-version", "different-artist", ...
};

/// Are two uploads the same recording? Conservative on purpose: a wrong merge hides a version the listener may want
/// ("live", "acoustic", a remix, a cover by someone else), so
///   * a different artist or a different version label is never a match,
///   * the same title and artist with a very different length drops below "likely",
///   * only the same ISRC (12 characters, both known) is certain.
/// High = merge; Medium = a likely duplicate for the current session only; Low = do not merge, filter conservatively.
MatchResult compareRecordings(const RecordingIdentity& a, const RecordingIdentity& b, const PulseConfig& config = {});

/// Same composition by the same primary artist, whatever the version (a remaster, a live take ...): used to avoid
/// stacking versions of one song next to each other.
bool sameWorkAndArtist(const RecordingIdentity& a, const RecordingIdentity& b);

/// A source upload (what plays a recording).
struct SourceRef {
    std::string provider;        ///< "youtube", "local"
    std::string itemId;          ///< video id, file path
};

/// Remembers the recordings seen so far and which uploads belong to which, so a later upload of a recording that
/// is already known resolves to the same canonical id.
class DuplicateIndex {
public:
    explicit DuplicateIndex(PulseConfig config = {}) : config_(config) {}

    struct Resolution {
        std::string canonicalId;      ///< the recording this upload belongs to (an existing one when merged)
        MatchLevel level = MatchLevel::None;
        double confidence = 0.0;
        bool merged = false;          ///< the id of an earlier recording was reused
        std::string reason;
    };

    /// Finds or creates the recording of `identity` and records `source` under it.
    Resolution resolve(const RecordingIdentity& identity, const SourceRef& source);

    /// The canonical id of an upload seen before ("" when unknown).
    std::string canonicalOf(const SourceRef& source) const;
    std::vector<SourceRef> sourcesOf(const std::string& canonicalId) const;
    std::size_t recordingCount() const { return identities_.size(); }
    void clear();

private:
    PulseConfig config_;
    std::unordered_map<std::string, RecordingIdentity> identities_;             // by canonical id
    std::unordered_map<std::string, std::vector<std::string>> byWork_;          // work id -> canonical ids
    std::unordered_map<std::string, std::string> sourceToCanonical_;            // "provider|item" -> canonical id
    std::unordered_map<std::string, std::vector<SourceRef>> canonicalSources_;
};

} // namespace lyric::core
