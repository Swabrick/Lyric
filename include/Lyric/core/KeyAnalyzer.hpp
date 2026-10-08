#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// A musical key: a tonic note plus major or minor mode.
struct MusicalKey {
    int tonic = 0;      ///< 0 = C, 1 = C#/Db, 2 = D ... 11 = B
    bool minor = false;

    /// e.g. "A minor", "F# major".
    std::string name() const;

    /// Position on the Camelot wheel used by DJs to mix harmonically:
    /// "8B" is C major, "8A" is A minor, and so on.
    std::string camelot() const;

    friend bool operator==(const MusicalKey&, const MusicalKey&) = default;
};

/// True if two keys blend well when played together: the same key, its
/// relative major/minor (same Camelot number, other letter), or a key a fifth
/// above/below (Camelot number +-1, same letter).
bool harmonicallyCompatible(const MusicalKey& a, const MusicalKey& b);

struct KeyEstimate {
    MusicalKey key;

    /// 0..1: how clearly this key beat the runner-up. Below ~0.2 the
    /// estimate is a guess (atonal music, noise, very short clips).
    double confidence = 0.0;
};

/// Estimates the musical key of a mono audio buffer (Module 1: "analyse
/// musical key").
///
/// Method: a "chromagram" - how much energy the clip has in each of the 12
/// note names, regardless of octave - is compared with the Krumhansl-
/// Kessler key profiles (listener-rated "how well does each note fit this
/// key" data) for all 12 major and 12 minor keys; the best match wins.
///
/// Returns std::nullopt for silence or clips shorter than about 3 seconds.
std::optional<KeyEstimate> estimateKey(const std::vector<float>& mono, double sampleRate);

} // namespace lyric::core
