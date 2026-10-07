# ADR 0002: Input-Stream Abstraction and C-ABI Plugin Interface

**Status:** Accepted

## Context

The handout (Section 4) requires the architecture to accept future
expansion - remote streaming (HLS/DASH, yt-dlp), torrent streaming, and
third-party plugins - *without a core rewrite*. Two specific provisions are
mandated: an abstract media source (`IInputStream`) instead of hard-coded
file paths, and a C-ABI plugin interface (`lyric_plugin.h`).

## Decision

### 1. `IInputStream`

`lyric::core::IInputStream` offers `read()`, `seek()`, `tell()` and
`getLength()` as specified, plus `isSeekable()` and `name()`:

- `isSeekable()` is needed because live streams cannot seek, and FFmpeg
  must be told so it does not try.
- `name()` is a file-name hint so FFmpeg can use the extension when
  guessing a container format.

`AudioDecoder` reads **only** through an `IInputStream`, using a custom
FFmpeg `AVIOContext` whose read/seek callbacks forward to the stream. The
older `decode(path, ...)` overload is now a thin wrapper that opens a
`FileInputStream` and calls the stream overload, so there is exactly one
decode code path - local files are not special-cased.

Implementations today: `FileInputStream` and `MemoryInputStream`. A future
HLS, socket or torrent source is a new subclass; the decoder does not change.

### 2. Plugin ABI

`include/Lyric/plugin/lyric_plugin.h` is plain C. A plugin is a shared
library exporting one function, `lyric_plugin_get_descriptor()`, returning a
descriptor with the plugin's metadata, an API version, a type, and a table of
function pointers. Three plugin types are defined: audio filter, visualizer,
metadata scraper.

Compatibility rules:

- `api_version` changes only for breaking changes; the host rejects any
  mismatch with a clear error.
- Every struct begins with `struct_size`, so fields can be appended in later
  versions without breaking existing plugins.
- No C++ types cross the boundary (no `std::string`, exceptions or virtual
  classes), because C++ has no stable ABI between compilers.

The host side (`loadPlugin()`, `LoadedPlugin`, `PluginAudioFilter`) wraps
`LoadLibrary`/`dlopen` in RAII and validates the descriptor before anything
is called. Plugin instances hold a shared reference to their library, so a
library can never be unloaded while its code is still running.

## Consequences

- Every decode goes through one abstraction, which satisfies the
  "no hard-coded `std::ifstream` / path strings" requirement and keeps
  remote sources a purely additive change.
- Custom I/O costs one extra virtual call per 32 KB read - negligible next
  to decoding.
- `AudioEngine` still queues tracks by path string. A later change will let
  it queue a stream *factory* instead, so a track can come from a URL; this
  is deliberately postponed until the first non-file source exists.
- Plugins run in-process with full privileges. This is acceptable for a
  course project; a production player would add signing or sandboxing.
- Plugin hosting is currently exercised only by an example gain plugin in the
  test suite; wiring plugin filters into the live audio chain comes with the
  UI settings screen.
