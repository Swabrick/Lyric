# Sound upgrade: signal path, controls and what is still open

This note describes the audio changes made for `LYRIC_AUDIO_EXPERIENCE_UPGRADE_SPECIFICATION.md`.

## Signal path (engine thread, blocks of 512 frames)

    decode threads -> per-track ring (8 s) -> mix / crossfade (+ song loudness gain, glides)
      -> [ block of 512 frames ]
      -> preamp (automatic headroom) -> 10-band EQ -> bass stage -> crossfeed -> plugins
      -> mono fold-down -> true-peak limiter -> last-resort guard
      -> output queue (~150 ms) -> device callback -> volume ramp -> miniaudio -> device

* `PlaybackDsp` owns everything between the preamp and the guard. Setters are atomics (any thread); filters are
  redesigned only between blocks on the engine thread. EQ gains and bass parameters glide (EQ 80 dB/s, bass
  ~40 ms), the preamp slews at 240 dB/s, so nothing clicks and nothing needs a ring-buffer flush.
* The output queue is **short on purpose** (`AudioEngine::setOutputQueueMs`, default 150 ms; it grows by 50 ms,
  up to 600, whenever the engine ever runs dry). The DSP runs on the block just before it enters the queue, so a
  control change is heard about 220 ms later (measured by `AudioEngineSoundTest.AnEqChangeIsHeardWithinAFractionOfASecond`).
  The queue used to hold ~5 s of already-processed audio.
* Around a change into a **stream** the queue is made deep (3.5 s) for the last 10 s of the song and the fade,
  because opening a stream can take longer than 150 ms.
* Waits on slow work (analysis, opening a stream) are limited to what the queued audio can cover on a real device
  (`waitBudget`), so playback no longer stalls while a song is analysed. Faster-than-real-time sinks (tests) still
  wait as long as needed.
* The limiter delays audio by `latencyFrames()` (~2 ms). The engine drops that many leading frames and lets the tail
  out at the end of the queue, so output length and marker positions stay exact.

## Opening the next song ahead of time (the stutter at a song change)

With the short output queue, anything slow at the moment of a song change is heard: opening a file or stream and
decoding its first samples takes tens to hundreds of milliseconds (more with a slow disk, an antivirus scan or a
network), and the queue only holds ~150 ms. The engine now opens the NEXT song 10 s before the change (25 s for a stream),
decoding into its own buffer, and uses that slot when the change happens (the plain gapless handoff too). If it is still not
ready when the fade is due, the engine keeps playing the current song and starts the fade when the next one can play, with a
shorter fade. `AudioEngine::setPrefetchSeconds` (0 = off) and `setSlotOpenDelayForTesting` exist so a test can reproduce the
stutter: with a 700 ms open and no lead time the queue starves at the change; with the lead time it never does
(`AudioEngineTransitionSmoothnessTest`).

## Loudness (Listening level)

`LoudnessMode` Off / Balanced / Strong / Night / Custom -> `ResolvedLoudness` (target, boost, cut, ceiling,
limiter assist). `computeLoudnessGain` clamps to the limits, then keeps the **true peak** under the ceiling.
Measurements come from `LoudnessCache` (one decode pass: integrated LUFS, LRA, sample and true peak), remembered
across runs in `loudness_cache.txt` keyed by file size + modification time + analysis version. A song that is not
measured yet plays at 0 dB and glides (about 1 s) to its gain when the measurement arrives. Album mode: songs
in one folder share the first song's wanted gain (a heuristic; real album tags are not read).

The old Smart-only "match loudness" is switched off in the application (`SettingsController::applyTransitions`);
the engine keeps it for library users when the new mode is Off (the library default is Off, the application sets
Balanced through `SoundController`).

## Bass Studio

`designBass(settings, sampleRate)` -> up to 7 filter sections (subsonic high-pass, shelf, two bells, low-mid trim,
deep shelf, sub bell). The combined response is measured and every boost is scaled down together if it passes the
character's cap (6 to 10 dB). **The profile numbers in `BassProcessor.cpp` are starting values from design intent
and still need listening tests on real devices and genres** (`kBassProfileVersion` is stored with the settings).
The A/B compare uses a K-weighted, pink-spectrum estimate of the loudness change, so it is approximate.

## Output devices

`AudioDeviceManager` lists devices (opaque hex ids). `AudioOutput` keeps the opened device after `stop()` (restart
costs no device open), opens a new route before leaving the old one on `selectDevice`, restores the old route if
the new one fails to start, and reports what was negotiated (`AudioRouteInfo`). A device that stops without being
asked sets `lost`; `SoundController` then falls back to the system default (if enabled). Real device removal and
exclusive mode were **not** testable here (see below).

## Speed

* `RingBuffer`: no division per sample; `pushMany` / `popMany` move whole blocks with one atomic update.
* Decoder threads push whole buffers, the engine reads decoded audio through a 4096-sample staging area, the device
  callback pops in bulk.
* DSP runs per block, flat EQ bands and an idle bass stage cost nothing, and a flat chain is bit-transparent.
* `lyric_core` is compiled with `-O2` even in Debug builds (CMake option `LYRIC_OPTIMIZE_CORE_IN_DEBUG`).
* Whole chain (EQ 10 bands + bass + headroom + limiter): about 0.7 % of one core. The per-sample ring buffer path
  it replaced took 476 ms (Debug-style) / 104 ms (optimised) per 120 s of audio; the bulk path takes 2 ms.

## Not done (spec priorities P2 and later)

Parametric / per-band-Q EQ, per-device profiles, compressor / dynamic bass, song-aware bass, sub-harmonic
synthesis, WASAPI exclusive mode and its fallbacks, OS device-change notifications (the list refreshes when the
Sound page opens or on demand), Bluetooth-specific latency handling, reading real album tags for album mode,
persisting full track analyses (only loudness is remembered).

## Settings files

`sound.ini` (app data): `output.device`, `output.autoFallback`, `level.*`, `headroom.auto`, `bass.*`.
`loudness_cache.txt` (app data): remembered loudness measurements.
