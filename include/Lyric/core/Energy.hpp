#pragma once

#include <optional>

namespace lyric::core {

/// A 0-10 "how energetic does this track feel" score, for the Now Playing
/// panel. It is a HEURISTIC blend of three measurable things, not a measured
/// physical quantity:
///   - loudness (EBU R128 LUFS):   quiet acoustic ~ -18, modern pop/EDM ~ -8
///   - tempo (BPM, weighted by how confident the tempo estimate is)
///   - spectral activity (mean onset strength, see meanOnsetStrength()):
///     how often and how hard the sound is "hit"
/// Weights are 40% loudness, 20% tempo, 40% activity. Silence scores 0.
///
/// `loudnessLufs` nullopt means silent. `bpm` 0 means no steady beat was
/// found (tempo then contributes a neutral value). Pure function of its
/// inputs, so it is cheap to test and to retune.
double computeEnergy(std::optional<double> loudnessLufs, double bpm, double bpmConfidence, double activity);

} // namespace lyric::core
