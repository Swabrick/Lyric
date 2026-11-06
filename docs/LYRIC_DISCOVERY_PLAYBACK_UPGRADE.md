# Lyric Discovery and Playback Upgrade

## Implemented in this pass

- Corrected the Discovery feed split: **Music** now combines taste-planned music shelves with YouTube Music home shelves; **For You** weaves music and general YouTube shelves, targeting a 60/40 shelf mix when enough shelves are available from both sources.
- Started both the YouTube Music and general YouTube home-feed requests during refresh. General YouTube shelves are no longer discarded.
- Added a dedicated YouTube Music search-response parser. Search responses are not browse-home responses; treating them as such could produce empty results and trigger the slower yt-dlp search fallback.
- Reduced the shared feed request timeout to 9 seconds so a stalled home-feed request does not hold the UI in a loading state for as long.
- Added a per-shelf artist cap to reduce repeated spotlighting of one performer.
- Added dedicated **Long listens** and **Playlists picked for you** discovery plans. Long listens receives a wider, more cinematic card treatment; albums remain a distinct planned shelf.
- Varied the Discovery composition: selected shelves use a featured lead item with Quick Picks, while other shelves retain horizontal cards. This avoids presenting every section as identical square tiles.
- Removed the duplicate initial refresh trigger from Discovery visibility/completion handling.
- Prevented taps on queue reorder/remove controls from also triggering the parent row's play action.
- Added live Now Playing spectrum visualizer modes: strip, bars and mirror, with an in-player style switcher.
- Routed online video cards to the existing libmpv VideoController using the YouTube watch URL.

## Validation and remaining work

- `DiscoverPlanner.cpp` compiles independently with C++20 and `-Wall -Wextra -Wpedantic`.
- Full CMake configuration could not proceed in this Linux environment because Qt 6 development files are unavailable. Therefore the Qt C++ translation units, QML, Windows build, and GoogleTest suite have not been fully validated here.
- Online video playback depends on the libmpv build having a working YouTube/yt-dlp URL resolver. The app now hands video cards to libmpv, but this path must be tested on the target Windows installation. If it fails, the next step is a dedicated yt-dlp best-video+audio resolver feeding the selected URL into VideoController.
- The queue row click propagation issue is addressed in QML. The separate brief duplicate appearance during a forward/next transition still needs a runtime reproduction and trace of the AudioEngine transition queue; it should not be called fixed based only on static inspection.
- Additional visualizer modes use the existing real-time spectrum engine. Further visual designs can be layered on this stable source without changing audio playback.
