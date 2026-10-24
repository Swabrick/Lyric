# ADR 0003: UI Architecture (Qt 6 / QML, thin C++ adapters)

**Status:** Accepted and implemented (video overlay: ADR 0006; glass: Mica/Acrylic
on Windows 11, see `GlassController`; artwork blur needs Qt 6.5+)

## Context

Module 5 asks for a polished, non-template interface with dynamic palette
extraction, glass/acrylic surfaces and a GPU-accelerated audio-reactive idle
canvas. The handout offers three UI routes (Qt 6 + QML, a custom
GLFW/Vulkan/Skia/ImGui shell, or a Rust/Tauri shell). The engine libraries
(`lyric_core`, `lyric_video`, `lyric_series`, `lyric_visual`) are plain C++
and must stay independent of any UI toolkit so they can be tested headlessly.

The visual design is fixed by five mockups supplied by the project owner;
the UI must reproduce them closely rather than approximate them.

## Decision

1. **Qt 6 with QML (handout option A).** Declarative, GPU-accelerated
   (scene graph), cross-platform, and already the toolchain's UI dependency.
   QML for layout and animation; C++ only where QML cannot do the job.
2. **The engine never includes Qt.** QML reaches it through small `QObject`
   adapters in the UI target (transport state, queue, library). The adapters
   own thread-marshalling: the UI polls `AudioEngine::snapshot()` (~60 Hz)
   instead of receiving engine-thread callbacks, so a flush or seek can never
   show an intermediate state.
3. **One QML module, `Lyric.UI`, compiled into the `lyric` executable**
   (`src/ui/UiModule.cmake`). It is `include()`d rather than
   `add_subdirectory()`'d because `qt_add_qml_module()` must run in the same
   directory scope as its executable (a dependency-cycle limitation of
   Qt 6.4-6.5).
4. **Design tokens in one singleton (`Theme.qml`)**, measured from the
   mockups: colours, sizes, type scale, motion durations. Screens never
   hard-code values.
5. **Only `QtQuick` primitives and `QtQuick.Shapes`.**
   No `QtQuick.Controls`: the design is custom everywhere, so Controls' styling
   layer would be fought rather than used, and each extra module is one more
   thing that can fail to deploy. Icons are stroked vector paths
   (`Icons.qml`), crisp at any size and tintable, with no image assets.
6. **Typeface: Inter, bundled** (SIL OFL, licence shipped in
   `src/ui/fonts/`). The mockups use an Inter-like face; bundling it makes the
   type identical on every machine.
7. **Video controls are drawn by a separate transparent, frameless overlay
   window above the libmpv window** (libmpv renders into a native window
   handle, and QML cannot draw on top of a native child window). Pixel-exact
   alternatives (mpv render API into a Qt texture) were rejected for
   complexity and because they replace the earlier `wid` decision.
8. **Glass/acrylic**: Windows DWM backdrop for the window, plus QML-side blur
   of artwork for in-app panels. Details are fixed when implemented.

## Now Playing adapter layer (added with the Home screen)

- `PlayerController` is the only object QML talks to for playback. It owns the
  `AudioEngine` (injectable, so tests drive the production code with a fake
  sound device), polls `snapshot()` at ~60 Hz on the GUI thread, and exposes
  properties: transport state, tags, artwork, palette, tempo/key/energy, the
  current lyric line.
- Lists are real item models (`QueueModel`, `LyricsModel`) so delegates are
  created lazily and a track change is one model reset.
- Artwork is served by a `QQuickImageProvider` (`image://cover/<path>`) that
  decodes, centre-crops and rounds on Qt's image thread; QML never decodes
  covers itself, and the K-Means palette is computed once per track change.
- "Up next" is `AudioEngine::upcomingPaths()`, which includes tracks already
  mixed into the output ahead of the speakers (the engine runs seconds ahead
  of what is audible). Click-a-queue-row, "previous" and "play these files"
  are all one engine primitive, `playOrder()`.
- Files whose names cannot be represented in the platform's narrow path
  encoding are refused with a visible notice instead of failing silently
  (see the open path-encoding item below).

## Consequences

- The shell and every screen can be rendered offscreen and compared with the
  mockups, and the engine remains testable without Qt.
- Polling means transport state is at most one frame stale.
- The overlay window for video needs its own input handling and must follow
  the video window's geometry.
- Paths are `std::string` in the engine and converted with the platform's
  narrow encoding; UTF-8 handling for non-ASCII filenames on Windows is an
  open item to settle in the library-scanner work.
