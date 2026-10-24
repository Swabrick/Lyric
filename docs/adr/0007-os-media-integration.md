# ADR 0007: Operating-system media integration (Module 6)

**Status:** Accepted - Linux complete; Windows has media keys, a tray icon and track-change pop-ups; SMTC pending

## Context

Module 6 asks for MPRIS v2 on Linux and the System Media Transport Controls on
Windows, so media keys, Bluetooth headset buttons, lock-screen widgets and
notification pop-ups control playback.

## Decision

A Qt-free interface, `IOsMediaBackend` (`OsMediaBackend.hpp`): the app tells it
what is playing (`MediaState`) and it reports commands (`MediaCommand`).
`OsMediaIntegration` (Qt) connects it to the player and the video controller,
prefers the video when one is open, and marshals every command to the GUI thread.

- **Linux: MPRIS v2** (`MprisBackend`, Qt D-Bus adaptors) on
  `org.mpris.MediaPlayer2.lyric`: identity, playback status, metadata (title,
  artist, album, length, cover art as a file URL), position, volume, can-go-next/
  previous, and the methods Play, Pause, PlayPause, Stop, Next, Previous, Seek,
  SetPosition (ignored for a stale track id), with `PropertiesChanged` signals.
  Desktop widgets, KDE Connect, `playerctl` and the desktop's media keys use it.
  Without a session bus it degrades to "not active".
- **Windows: media keys** (`WinMediaKeys.cpp`): the four media virtual keys are
  registered as hot keys on a hidden window. This covers keyboards
  and Bluetooth headset buttons, which Windows delivers as these keys, and works
  while Lyric is in the background.
- **Windows: notification-area icon and pop-ups** (same file, plain Win32,
  `Shell_NotifyIconW`). The icon's tooltip shows "title - artist"; when the track
  changes while another program has the focus, a balloon notification (a toast on
  Windows 10/11) shows title and artist - album. No pop-up while Lyric itself is in
  front, none for a paused track, and at most one every 3 s so skipping through
  tracks does not stack them. Clicking the icon or the pop-up raises Lyric's window.
  The hidden helper window is a top-level window, not message-only, because only a
  top-level window can own a tray icon and receive `TaskbarCreated` (the icon is
  re-added after Explorer restarts). This is the handout's "OS notification popups".
- **Windows: SMTC (lock-screen card, volume-flyout tile) is not implemented.**
  It needs the WinRT interfaces (`ISystemMediaTransportControls`). The cross
  headers used for verification here ship `systemmediatransportcontrolsinterop.h`
  but a stubbed `windows.media.h` without the SMTC types, so code against them
  cannot be compiled, let alone tested, outside a full Windows SDK / current
  MSYS2 environment. Hand-declaring COM vtables that cannot be tested was judged
  more dangerous than leaving the feature out. CMake therefore *probes* the real
  toolchain (`LYRIC_TOOLCHAIN_HAS_SMTC_HEADERS`) and reports the result at
  configure time; if the headers are present, SMTC can be added behind the same
  `IOsMediaBackend` with no other change.

Settings shows which backend is active and what it does and does not cover.

## Consequences

- Everything above the backend (state building, command routing, video priority,
  seek/volume) is cross-platform and tested with a recording backend; the MPRIS
  backend is tested end to end against a private D-Bus session with `busctl`.
- The Windows backend (media keys, tray icon, pop-ups) is verified only to compile warning-free under mingw-w64 g++ (`-Wall -Wextra -Wpedantic`);
  running it needs a Windows machine.
