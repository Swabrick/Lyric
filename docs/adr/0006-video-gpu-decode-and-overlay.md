# ADR 0006: Video playback - GPU decode and the controls overlay

**Status:** Accepted (GPU/CPU figures to be measured on target hardware)

## Context

Module 3 asks for hardware-decoded, zero-copy video (VA-API / NVDEC / D3D11VA) with
CPU use below 3% on 4K60, ASS subtitles with embedded fonts, and crash-safe
resume. ADR 0001 chose libmpv for video. The design must also show our own
controls over the picture (mockup 1).

## Decision

1. **libmpv draws into a native child window** (`wid` option) owned by our
   window (`VideoSurface`). With `hwdec=auto`, mpv selects the platform decoder
   (D3D11VA on Windows, VA-API/NVDEC elsewhere) and renders with its GPU
   output; decoded frames stay in video memory from decode to present. We do not
   use the render API, which would route frames through our compositor.
   `hwdec-current` is read back and shown in the overlay ("GPU decode:
   d3d11va"), so the claim is visible rather than assumed.
2. **Controls are a separate transparent, frameless window** laid exactly over
   the video (`VideoOverlay.qml`), following the main window. A native child
   window is composited *above* Qt Quick content, so QML cannot draw over it
   in the same window. The overlay window keeps the keyboard and mouse, so shortcuts
   work and mpv's own OSC/bindings are switched off.
3. **Logic outside the UI.** `IVideoBackend` abstracts the player; `VideoSession`
   (resume, periodic save, tracks, subtitle delay, end-of-file) and
   `OverlayVisibility` (when controls show/hide) are Qt-free and tested with a
   fake backend and a fake clock. `MpvPlayer` is a thin wrapper, tested against
   a synthetic lavfi source.
4. **Resume** is stored in SQLite (`PlaybackStateStore`): position, audio track,
   subtitle track, subtitle delay, duration. Saved every 3 s and on every change
   and on close; the credits (last 30 s) and the first 10 s are not resumed.
5. **Subtitles:** mpv renders ASS through libass and extracts fonts embedded in
   `.mkv`; no extra code is needed, only track and delay control.

## Consequences

- The picture is untouched by Qt, so it stays on the GPU; the cost is a second
  window to keep aligned (a 150 ms poll plus move/resize signals) and the
  overlay needs `Qt.Tool` so it has no taskbar entry.
- Windows transparency of the overlay relies on the system compositor (DWM); on
  setups without one the controls would be opaque.

## How the 3% target is measured

Play a 4K60 HEVC file in Lyric; in PowerShell:
`typeperf "\Process(lyric)\% Processor Time" -sc 30` (divide by the number of
logical processors) and compare the overlay's "GPU decode" readout. If it reads
`software`, the decoder is not hardware and the 3% target cannot hold.
