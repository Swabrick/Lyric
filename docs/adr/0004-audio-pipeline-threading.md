# ADR 0004: Audio pipeline threading model

**Status:** Accepted

## Context

Module 1 requires gapless playback, loudness-matched and beat-aware crossfades,
a 10-band EQ and BS2B crossfeed, all without audible glitches. The audio
device callback is a hard real-time context: it must never wait for a lock,
allocate, or touch the disk. At the same time the UI changes DSP settings
(EQ sliders, crossfeed, plugins) while sound plays, and the queue is edited
from the UI.

## Decision

Four kinds of thread, with strictly one-directional hand-offs:

| Thread | Does | Talks to the others through |
|---|---|---|
| **Device callback** (miniaudio) | pops finished samples and hands them to the sound card | the lock-free ring only |
| **Engine (producer)** | decodes the current track, applies loudness gain, blends the crossfade, then runs EQ -> BS2B -> plugin filters -> clip guard, and pushes frames | writes the ring; reads atomics and the queue mutex |
| **Pre-decode threads** (one per upcoming track) | decode and resample the next track(s) ahead of time, so the next track is ready in memory before the current one ends | a per-track buffer the engine thread pops from |
| **GUI thread** | controllers, QML, library | polls `AudioEngine::snapshot()` about 60 times a second; never called back from audio threads |

1. **One lock-free SPSC ring (`RingBuffer<float>`, ~5 s of stereo at 48 kHz)**
   separates the engine from the device. Neither side can block the other. The
   5 s is also what makes the engine tolerant of a slow disk or a busy CPU:
   it stays seconds ahead of the speakers.
2. **All DSP state is touched by exactly one thread: the engine thread.** The
   equaliser, crossfeed and plugin instances are never shared. Settings arrive
   as *requests*:
   - EQ gains: `std::atomic<double>` per band plus a dirty bitmask; the engine
     applies a changed band at the start of the next frame.
   - BS2B preset: an atomic request slot; on/off: an atomic bool.
   - Plugin filters: built on the caller's thread, published under a mutex with
     a generation counter; the engine thread picks up a new chain when the
     counter changes (a relaxed atomic read per frame, the mutex only on change).
   - Queue edits: the waiting queue is guarded by a mutex that the engine only
     holds for an instant.
3. **The UI never sees "what the engine just produced".** `snapshot()` is
   derived from what has *left the ring* (track, position, state), so titles
   change when the next track becomes *audible*, not when it was mixed.
4. **Gapless** comes from the ring itself: the next track's first frames follow
   the previous track's last frames in the same stream, so there is no device
   re-open between tracks. A crossfade is just samples blended before the push.

## Consequences

- No locks, no allocation in the device callback; underruns can only come from
  the producer failing to keep 5 s ahead.
- **Known cost: a control change is heard only after the look-ahead drains**
  (up to ~5 s for EQ, crossfeed and plugin changes). The alternative - applying
  DSP after the ring, in the callback - would put filter code and its state in
  the real-time thread. Shrinking the ring or flushing part of it on an EQ change
  are the two options if this matters; both are small, local changes.
- Every track is decoded and resampled to the output format by its own pre-decode
  thread (`AudioDecoder`, libswresample), so a change of sample rate between tracks
  never reaches the ring or the device.
- Because DSP runs on the producer, it is deterministic and unit-testable with
  a recording sink instead of a sound card (`tests/support/RecordingSink.hpp`).

## Verification

`tests/core/AudioEngine*Test.cpp` (transport, crossfade, queue editing, DSP
controls, plugin filter), `RingBufferTest.cpp`; ASan/UBSan clean.
