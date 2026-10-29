# Lyric - architecture overview

```
 QML screens (src/ui/*.qml)           Qt controllers (src/ui/*Controller.cpp)       Engine libraries (no Qt)
 ───────────────────────────          ───────────────────────────────────────       ───────────────────────────
 Home, Now Playing, Library,   ◄────► PlayerController   ──► QueueFeeder ► ContextDeck   lyric_core   src/core
 Series, Settings,                    LibraryController      (what to queue)  (SQLite)      lyric_visual src/visual
 video page + overlay window          SeriesController   ──► SeriesLibrary                  lyric_series src/series
 idle canvas, mini player             VideoController    ──► VideoSession ► IVideoBackend   lyric_video  src/video
                                      SettingsController ──► SettingsStore                 (MpvPlayer = libmpv)
                                      PluginController   ──► PluginManager
                                      OsMediaIntegration ──► IOsMediaBackend (MPRIS / media keys)
                                      GlassController        (Mica / Acrylic)
```

## Rule of the design

**Decisions live in Qt-free classes; Qt classes only adapt them.** Everything
that can be wrong in an interesting way - shuffle fairness, resume rules,
gap detection, overlay timing, plugin on/off, settings parsing - is a plain C++
class with unit tests and no UI or device. The Qt controllers translate between
those classes and QML properties, and are exercised end-to-end by a headless
harness (`tools/sandbox/ui/ctl_test.cpp`).

## Libraries

| Library | Module | Highlights |
|---|---|---|
| `lyric_core` | 1, 2, 6 | `AudioEngine` (decode threads, ring buffer, crossfade planner, loudness, EQ, BS2B, plugin chain), `ShuffleEngine`, `ContextDeck`, `QueueFeeder`, `LibraryDatabase`, `SettingsStore`, `PluginManager`, `InputStreamRegistry`, `IInputStream` |
| `lyric_visual` | 5 | K-Means palette, FFT `SpectrumAnalyzer`, bar resampling/smoothing |
| `lyric_series` | 4 | filename parser, `SeriesCatalogue` (gaps), `MediaProbe` (FFmpeg), `QualityAnalyzer`, `SeriesLibrary` |
| `lyric_video` | 3 | `IVideoBackend`/`MpvPlayer`, `PlaybackStateStore`, `VideoSession`, `OverlayVisibility` |
| `lyric` (app) | 5, 6 | QML UI module `Lyric.UI` + controllers |

## Threads

See ADR 0004: GUI thread, one engine (producer) thread, one pre-decode thread
per upcoming track, the device callback. Cross-thread control is atomics, one
mutex-guarded queue, and a lock-free single-producer/single-consumer ring.

## Where the handout's items live

| Handout item | Where |
|---|---|
| Gapless, dual buffering, LUFS, adaptive crossfade, 10-band EQ, BS2B | `AudioEngine`, `TransitionPlanner`, `LoudnessMeter`, `Equalizer`, `BS2B` |
| Persistent Fisher-Yates deck, SHA-256 identity, mid-deck insertion, reset | `ShuffleEngine` (folder scan) and `ContextDeck` (per list); ADR 0005 |
| libmpv, GPU decode, libass, resume | `MpvPlayer`, `VideoSession`, `PlaybackStateStore`; ADR 0006 |
| Regex episode parsing, gaps, quality anomalies | `FilenameParser`, `SeriesCatalogue`, `QualityAnalyzer`, `SeriesLibrary` |
| K-Means palette, FFT idle canvas, glass | `KMeans`, `SpectrumAnalyzer`, `SpectrumItem`, `IdleCanvas.qml`, `GlassController` |
| MPRIS / SMTC | `MprisBackend`, `WinMediaKeys`; ADR 0007 (tray icon + pop-ups; SMTC pending) |
| YouTube feed, streaming, downloads | `YtFeed`, `YtResolver`, `YtDlp`, `YouTubeController`, `HttpInputStream`; ADR 0008 |
| `IInputStream`, plugin ABI | `IInputStream`, `InputStreamRegistry`, `lyric_plugin.h`, `PluginManager`; ADR 0002 |

## Extending

- **A new stream source** (HLS, HTTP, torrent): implement `IInputStream`, register its
  URI scheme with `InputStreamRegistry::registerScheme`.
- **A new OS integration** (SMTC): implement `IOsMediaBackend`, return it from
  `createPlatformMediaBackend()`.
- **A plugin:** see `include/Lyric/plugin/lyric_plugin.h` and `tests/plugin/TestGainPlugin.cpp`.
