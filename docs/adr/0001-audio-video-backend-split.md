# ADR 0001: Split Audio/Video Playback Backends

**Status:** Accepted

## Context

The handout's Module 1 requires custom, low-level control over raw audio
samples: a hand-written ring buffer, a 10-band parametric EQ, BS2B
crossfeed, and custom crossfade curves. Module 3 requires zero-copy,
hardware-accelerated video decode with subtitle rendering.

libmpv is an excellent, battle-tested all-in-one player, but it does not
easily expose raw, uncompressed PCM samples for external processing - it
is designed to own the entire decode-to-output pipeline itself. Routing
Module 1's DSP requirements through libmpv would mean fighting the
library's design instead of using it.

## Decision

Use two backends for two different jobs:

- **Video playback (Module 3):** libmpv. It already solves hardware
  decode, zero-copy rendering, and subtitle rendering well; there is no
  benefit to reimplementing that.
- **Audio-only playback (Module 1):** a custom pipeline built directly on
  FFmpeg's `libavcodec` / `libavformat` / `libswresample` for decoding,
  our own `RingBuffer<T>` and DSP code (EQ, BS2B, crossfade) for
  processing, and `miniaudio` for sending the final processed samples to
  the OS audio device (WASAPI on Windows).

## Consequences

- More code to write and test for Module 1 (a real decode pipeline
  instead of a thin wrapper around libmpv), but it satisfies the
  handout's requirement that our own DSP code actually touches the
  samples.
- Two decode/media libraries (libmpv and FFmpeg) are linked into the
  project instead of one. This is explicitly allowed by the handout's
  Section 2, which lists both as acceptable playback backend options.
- `miniaudio` is vendored as a single header file under `third_party/`
  rather than installed via MSYS2, since it has no MSYS2 package and
  does not need one.
