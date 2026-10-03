#pragma once

namespace lyric::core {

/// Pure timing logic for when AudioEngine should begin crossfading into
/// the next track: once fewer than (or exactly) `crossfadeDurationFrames`
/// frames remain in the currently playing track.
///
/// Pulled out as a free function - rather than left inline inside
/// AudioEngine's threaded decode/mix code - specifically so this one
/// piece of real decision logic is unit-testable without needing to spin
/// up real threads, decoders, or audio devices. Everything else about
/// crossfade timing genuinely does need a running engine to verify.
inline bool isInCrossfadeWindow(long framesRemaining, long crossfadeDurationFrames) {
    return framesRemaining >= 0 && framesRemaining <= crossfadeDurationFrames;
}

} // namespace lyric::core
