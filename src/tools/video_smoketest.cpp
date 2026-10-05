// Command-line smoke test for Module 3's MpvPlayer: opens a plain Win32
// window and plays a video file in it via hardware-accelerated libmpv.
// This is throwaway/development code, decoupled from Qt on purpose -
// embedding this player's window inside the real UI is a Module 5
// concern; the player logic itself doesn't change when that happens.

#include "Lyric/video/MpvPlayer.hpp"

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

    if (!player.loadFile(argv[1])) {
        std::cerr << "MpvPlayer: loadFile() failed\n";
        return 1;
    }

    std::cout << "Playing '" << argv[1] << "' - close the window to exit.\n";

    MSG msg;
    bool running = true;
    int tickCount = 0;

    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        player.processEvents();

        // Print a status line roughly once a second (Sleep(10) * 100).
        if (++tickCount % 100 == 0) {
            std::cout << "pos=" << player.position() << "s / dur=" << player.duration()
                      << "s  hwdec=" << player.hwdecCurrent() << "\n";
        }

        Sleep(10);
    }

    return 0;
}
