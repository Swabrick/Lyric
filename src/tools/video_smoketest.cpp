// Command-line smoke test for Module 3's MpvPlayer: opens a plain Win32
// window and plays a video file in it via hardware-accelerated libmpv,
// saving/restoring playback position via PlaybackStateStore so you can
// close and reopen on the same file to confirm resume works. This is
// throwaway/development code, decoupled from Qt on purpose - embedding
// this player's window inside the real UI is a Module 5 concern; the
// player logic itself doesn't change when that happens.

#include "Lyric/video/MpvPlayer.hpp"
#include "Lyric/video/PlaybackStateStore.hpp"

#include <windows.h>

#include <iostream>

using namespace lyric::video;

namespace {

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

HWND createPlayerWindow(HINSTANCE instance) {
    const wchar_t* className = L"LyricVideoSmoketestWindow";

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = className;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&windowClass);

    return CreateWindowExW(0, className, L"Lyric - Video Smoketest", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 960, 540,
                            nullptr, nullptr, instance, nullptr);
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: lyric_video_smoketest <path-to-video-file>\n";
        return 1;
    }

    const std::string path = argv[1];

    HINSTANCE instance = GetModuleHandle(nullptr);
    HWND hwnd = createPlayerWindow(instance);
    if (!hwnd) {
        std::cerr << "Failed to create window\n";
        return 1;
    }
    ShowWindow(hwnd, SW_SHOW);

    MpvPlayer player;
    if (!player.initialize(hwnd)) {
        std::cerr << "MpvPlayer: initialize() failed\n";
        return 1;
    }

    PlaybackStateStore stateStore;
    if (!stateStore.open("lyric_playback_state.sqlite3")) {
        std::cerr << "PlaybackStateStore: open() failed - continuing without resume support\n";
    }

    if (!player.loadFile(path)) {
        std::cerr << "MpvPlayer: loadFile() failed\n";
        return 1;
    }

    // Give mpv a moment to actually open the file before trying to seek -
    // seeking before the file is loaded is simply ignored.
    for (int i = 0; i < 50 && player.duration() == 0.0; ++i) {
        player.processEvents();
        Sleep(10);
    }

    auto saved = stateStore.load(path);
    if (saved && saved->positionSeconds > 1.0) {
        std::cout << "Resuming from " << saved->positionSeconds << "s (previously saved)\n";
        player.seek(saved->positionSeconds, false);
    } else {
        std::cout << "Starting from the beginning (no saved resume point)\n";
    }

    std::cout << "Playing '" << path << "' - close the window to exit.\n";

    MSG msg;
    bool running = true;
    int tickCount = 0;

    // Last position read while mpv was definitely still alive. The final
    // save (after the loop) uses THIS cached value, never a fresh
    // player.position() call, because once the window closes mpv shuts
    // itself down and time-pos reads back as 0.
    double lastKnownPosition = 0.0;

    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        // IMPORTANT: `break` above only leaves the inner message loop.
        // Without this check the rest of the body would run once more
        // AFTER the window was destroyed, read position() == 0 from the
        // dead mpv instance, and overwrite lastKnownPosition with 0.
        if (!running) {
            break;
        }

        player.processEvents();
        ++tickCount;

        // Only accept a sane reading - never let a failed/zero read
        // clobber a good cached value.
        const double currentPosition = player.position();
        if (currentPosition > 0.0) {
            lastKnownPosition = currentPosition;
        }

        // Status line roughly once a second.
        if (tickCount % 100 == 0) {
            std::cout << "pos=" << lastKnownPosition << "s / dur=" << player.duration()
                      << "s  hwdec=" << player.hwdecCurrent() << "\n";
        }

        // Save resume state roughly every 2 seconds.
        if (tickCount % 200 == 0) {
            PlaybackState state;
            state.path = path;
            state.positionSeconds = lastKnownPosition;
            if (!stateStore.save(state)) {
                std::cerr << "PlaybackStateStore: periodic save FAILED\n";
            }
        }

        Sleep(10);
    }

    // Final save on clean exit, using the cached value (see above).
    PlaybackState finalState;
    finalState.path = path;
    finalState.positionSeconds = lastKnownPosition;
    if (stateStore.save(finalState)) {
        std::cout << "Saved resume point: " << lastKnownPosition << "s\n";
    } else {
        std::cerr << "PlaybackStateStore: final save FAILED\n";
    }

    return 0;
}
