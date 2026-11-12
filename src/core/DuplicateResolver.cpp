#include "Lyric/core/DuplicateResolver.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace lyric::core {

namespace {

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

// Word overlap of two titles (Jaccard), 0..1.
double titleOverlap(const std::string& a, const std::string& b) {
    const auto wa = words(a);
    const auto wb = words(b);
    if (wa.empty() || wb.empty()) return 0.0;
    std::set<std::string> sa(wa.begin(), wa.end()), sb(wb.begin(), wb.end());
    std::size_t inter = 0;
    for (const std::string& w : sa) inter += sb.count(w);
    const std::size_t uni = sa.size() + sb.size() - inter;
    return uni == 0 ? 0.0 : static_cast<double>(inter) / static_cast<double>(uni);
}

MatchLevel levelFor(double confidence, const PulseConfig& c) {
    if (confidence >= c.duplicateHigh) return MatchLevel::High;
    if (confidence >= c.duplicateMedium) return MatchLevel::Medium;
    if (confidence >= c.duplicateLow) return MatchLevel::Low;
    return MatchLevel::None;
}

std::string key(const SourceRef& s) { return s.provider + "|" + s.itemId; }

} // namespace

MatchResult compareRecordings(const RecordingIdentity& a, const RecordingIdentity& b, const PulseConfig& config) {
    MatchResult r;
    if (!a.valid() || !b.valid()) { r.reason = "unidentified"; return r; }

    if (!a.isrc.empty() && a.isrc == b.isrc) {
        r.level = MatchLevel::High;
        r.confidence = 1.0;
        r.reason = "isrc";
        return r;
    }
    if (a.normalizedArtist != b.normalizedArtist) {
        // Unknown artist on one side cannot confirm a match, but does not rule one out either.
        if (a.normalizedArtist.empty() || b.normalizedArtist.empty()) {
            if (a.normalizedTitle == b.normalizedTitle && a.versionLabel == b.versionLabel) {
                r.confidence = 0.35;
                r.level = levelFor(r.confidence, config);
                r.reason = "artist-unknown";
            } else {
                r.reason = "artist-unknown-title-differs";
            }
            return r;
        }
        r.reason = "different-artist";
        return r;
    }
    if (a.versionLabel != b.versionLabel) {
        // A remaster / live take of the same song is a real, separate recording: never a match, but a hint for callers.
        r.confidence = a.normalizedTitle == b.normalizedTitle ? 0.2 : 0.0;
        r.level = MatchLevel::None;
        r.reason = "different-version";
        return r;
    }

    double confidence;
    if (a.normalizedTitle == b.normalizedTitle) {
        confidence = 0.85;
        r.reason = "same-recording";
    } else {
        const double overlap = titleOverlap(a.normalizedTitle, b.normalizedTitle);
        if (overlap < 0.8) { r.reason = "different-title"; return r; }
        confidence = 0.55 + 0.2 * overlap;   // a reordering or a stray word: likely, not certain
        r.reason = "close-title";
    }

    if (a.durationMs > 0 && b.durationMs > 0) {
        const double diff = std::abs(static_cast<double>(a.durationMs - b.durationMs)) / 1000.0;
        if (diff <= config.durationTightSeconds) confidence += 0.10;
        else if (diff <= config.durationLooseSeconds) confidence += 0.04;
        else if (diff <= config.durationMismatchSeconds) confidence -= 0.20;
        else if (diff <= 30.0) confidence -= 0.40;
        else confidence -= 0.60;
    } else {
        confidence -= 0.05;                  // no length to confirm it
    }
    if (!a.normalizedAlbum.empty() && a.normalizedAlbum == b.normalizedAlbum) confidence += 0.03;
    // Both readings have to be trustworthy for a confident verdict.
    confidence *= 0.5 + 0.5 * std::min(a.identityConfidence, b.identityConfidence);
    r.confidence = std::clamp(confidence, 0.0, 1.0);
    r.level = levelFor(r.confidence, config);
    return r;
}

bool sameWorkAndArtist(const RecordingIdentity& a, const RecordingIdentity& b) {
    return a.valid() && b.valid() && a.workId == b.workId && a.normalizedArtist == b.normalizedArtist;
}

DuplicateIndex::Resolution DuplicateIndex::resolve(const RecordingIdentity& identity, const SourceRef& source) {
    Resolution out;
    if (!identity.valid()) {
        out.canonicalId = source.provider + ":" + source.itemId;   // cannot be identified: its own, unmerged, entry
        out.reason = "unidentified";
        return out;
    }
    // The same upload again.
    if (const auto it = sourceToCanonical_.find(key(source)); it != sourceToCanonical_.end()) {
        out.canonicalId = it->second;
        out.level = MatchLevel::High;
        out.confidence = 1.0;
        out.merged = false;
        out.reason = "same-source";
        return out;
    }

    // The best High match among the recordings of the same work.
    std::string bestId;
    MatchResult best;
    if (const auto w = byWork_.find(identity.workId); w != byWork_.end()) {
        for (const std::string& candidateId : w->second) {
            const RecordingIdentity& known = identities_.at(candidateId);
            const MatchResult m = compareRecordings(identity, known, config_);
            if (m.confidence > best.confidence) { best = m; bestId = candidateId; }
        }
    }
    std::string canonical;
    if (!bestId.empty() && best.level == MatchLevel::High) {
        canonical = bestId;
        out.merged = true;
    } else {
        canonical = identity.canonicalId;
        // The id is made from title, artist and version, so a different recording that happens to share them (a very
        // different length, say) must not reuse it: it gets its own, suffixed id instead of being silently merged.
        if (identities_.count(canonical)) {
            int n = 2;
            while (identities_.count(identity.canonicalId + "~" + std::to_string(n))) ++n;
            canonical = identity.canonicalId + "~" + std::to_string(n);
        }
        RecordingIdentity stored = identity;
        stored.canonicalId = canonical;
        identities_[canonical] = stored;
        byWork_[identity.workId].push_back(canonical);
    }
    out.canonicalId = canonical;
    out.level = best.level;
    out.confidence = best.confidence;
    out.reason = best.reason;
    // Keep the longest known length and the best-trusted reading of a merged recording.
    if (out.merged) {
        RecordingIdentity& known = identities_[canonical];
        if (known.durationMs == 0) known.durationMs = identity.durationMs;
        if (known.isrc.empty()) known.isrc = identity.isrc;
        known.identityConfidence = std::max(known.identityConfidence, identity.identityConfidence);
    }
    sourceToCanonical_[key(source)] = canonical;
    canonicalSources_[canonical].push_back(source);
    return out;
}

std::string DuplicateIndex::canonicalOf(const SourceRef& source) const {
    const auto it = sourceToCanonical_.find(key(source));
    return it == sourceToCanonical_.end() ? std::string() : it->second;
}

std::vector<SourceRef> DuplicateIndex::sourcesOf(const std::string& canonicalId) const {
    const auto it = canonicalSources_.find(canonicalId);
    return it == canonicalSources_.end() ? std::vector<SourceRef>{} : it->second;
}

void DuplicateIndex::clear() {
    identities_.clear();
    byWork_.clear();
    sourceToCanonical_.clear();
    canonicalSources_.clear();
}

} // namespace lyric::core
