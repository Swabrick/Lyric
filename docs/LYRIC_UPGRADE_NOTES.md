# Lyric upgrade notes

## What changed

### Search responsiveness
- Reduced search debounce from 260 ms to 110 ms.
- Recent search results are displayed immediately from the in-memory cache instead of waiting for a new request.
- Search cache lifetime is now 15 minutes.
- Existing direct YouTube Music search remains the primary path; yt-dlp remains the fallback.

### More varied song continuation
- Same-artist similarity is now a modest bonus instead of the strongest ranking signal.
- Local-library similar-song playlists default to at most two tracks per artist, with a fill pass for small libraries.
- Online radio additions now cap each artist across the whole generated session, not just one fetch batch.
- If YouTube radio returns no usable tracks, fallback discovery searches around the selected song and artists similar to its performer.
- Existing repeat avoidance and explicit-content filtering remain in place.

### Transition engine
- Preserved the existing analysis, transition-planning and audio-engine integration.
- The repository already supports asynchronous track analysis, confidence-gated beat matching, half/double-time handling, a bounded tempo adjustment, harmonic-aware fade duration, loudness matching and a safe crossfade fallback.
- No unsupported DSP dependencies were added.

### UI refinement
- Sharpened shared surface/border colours and accent contrast.
- Increased search field height and improved focus treatment and typography.
- Refined discovery card artwork rounding and title typography.
- Existing page structure, navigation and playback controls remain intact.

## Validation performed in the build environment

- Compiled `SimilarityRanker.cpp` with the available C++20 compiler using `-Wall -Wextra -Wpedantic` and ran a focused smoke test for the artist cap and similarity priority: passed.
- Full CMake configure/build and GoogleTest suite could not be run in this environment because Qt 6 development files are not installed. The project's documented Windows MSYS2 CLANG64 environment is the intended build environment.
- Online search speed and real YouTube radio diversity require an internet-connected runtime test.

## Known limitations

- Network latency and YouTube response quality cannot be made literally instantaneous by application code.
- Persistent, versioned audio-feature caching and the more advanced structure/spectral/vocal analysis described in the full transition specification remain future work.
- Listening tests on real music are still required to tune transition quality.
