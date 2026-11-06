# Lyric repository assessment

## Stack and application shape

- Native desktop application using C++20/23, Qt 6 / Qt Quick (QML), CMake and Ninja.
- Windows 11 is the documented primary target; Linux is also supported.
- Audio output uses miniaudio, decoding uses FFmpeg, with project-owned DSP and analysis code.
- Video playback uses libmpv.
- SQLite is used for library and playback-related persistence; GoogleTest is the test framework.
- Main entry point: `src/main.cpp`.
- QML application shell: `src/ui/Main.qml`; page components live under `src/ui/pages/`.

## Existing playback and analysis architecture

- `PlayerController` owns the application-facing playback controls and the `AudioEngine`.
- `AudioEngine` manages decoding, buffering, queue handoff, crossfades, tempo-rate glide and output.
- `TrackAnalyzer` extracts loudness, tempo/beat phase and opening/closing key estimates from decoded audio.
- `TrackAnalysisCache` deduplicates asynchronous analysis requests for a track path during the current process.
- `TransitionPlanner` produces a pure transition plan from the outgoing/incoming analysis, including loudness correction, key-aware fade duration, beat-sync eligibility and tempo adjustment.
- `AudioEngine.cpp` requests analysis for the upcoming track, prepares the plan ahead of the transition deadline, and falls back to a plain crossfade if analysis is missing or late.
- The engine uses its own playback/producer thread and a buffered output path; expensive analysis is not performed inside the device callback.

## Online search and streaming architecture

- `YouTubeController` owns online search, feed discovery, queue extension and download orchestration.
- Search first uses YouTube Music's direct JSON search endpoint. If its response cannot be parsed or is empty, it falls back to yt-dlp flat search.
- Stream resolution is handled by `YtResolver`, which keeps worker helpers warm and prefetches upcoming tracks.
- Search results are displayed by `src/ui/pages/DiscoverPage.qml`.
- A selected online song starts a one-track online session; `onlineQueueLow` asks `YouTubeController::extendRadio` to extend playback using YouTube's radio endpoint.

## Integration decisions

- Kept the existing Qt/C++ and playback architecture. No new framework, microservice, or audio dependency was introduced.
- Kept the current transition planner and audio engine rather than replacing them with a second mixer.
- Reduced the artist-identity weight in the local-library similarity scorer and lowered the default per-artist cap to two, so musical similarity drives selection and the seed artist remains present without dominating.
- Applied a session-wide per-artist cap to online radio additions. If the radio endpoint produces no usable new tracks, fallback search now searches around the seed song and related artists rather than searching only the seed artist's catalogue.
- Reduced search debounce and added immediate rendering for recent cached results. Increased in-memory search-cache freshness to 15 minutes.
- Refined shared theme tokens and search/card styling instead of restructuring screens or removing controls.

## Constraints and remaining gaps against the supplied specification

The supplied specification is broader than the repository's existing implementation. This upgrade strengthens the existing implementation but does not claim every item in that specification is complete.

- `TrackAnalysisCache` is in-memory and keyed by path; persistent versioned feature storage and robust content-fingerprint invalidation are not yet implemented.
- Analysis currently exposes a compact feature set (tempo/beat phase, opening/closing key, loudness, peak and energy). It does not yet persist full beat timestamp arrays, downbeats, section labels, mix-in/out candidates, spectral-band curves or per-feature uncertainty metadata.
- Transition selection is based on the next queued track and the current analysis. There is no separate broad candidate-pool ranker that scores every possible online candidate by all transition features.
- The current planner supports beat synchronization, tempo-rate adjustment, harmonic-aware fade length and loudness matching, but does not implement phrase-boundary detection, vocal-activity detection, automated EQ crossfade curves, a dedicated limiter, or full DSP latency accounting as described in the specification.
- Online radio quality and availability remain dependent on YouTube's service responses and metadata. No client can guarantee network search results arrive instantaneously.
- Rubber Band, Essentia and librosa were not added. No new third-party licence or packaging burden was introduced.

These gaps are documented rather than hidden behind fabricated feature data or claims of full DJ-grade mixing.
