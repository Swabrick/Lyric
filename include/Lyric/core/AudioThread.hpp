#pragma once

namespace lyric::core {

/// Asks the operating system to schedule the calling thread ahead of ordinary threads (the engine thread must
/// refill the output queue on time even while the UI is busy). Best effort: does nothing where unsupported.
void raiseCurrentThreadForAudio();

}  // namespace lyric::core
