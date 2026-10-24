// Windows media integration without WinRT:
//  * Media keys. Keyboards' media keys and most Bluetooth headsets' play / pause /
//    next / previous buttons arrive as the "media" virtual keys; registering them as
//    hot keys on a hidden window makes them work while Lyric is in the background too.
//  * A notification-area icon whose tooltip shows what is playing, and a pop-up
//    ("toast" on Windows 10/11) when the track changes while Lyric is NOT the
//    foreground application. Clicking the icon brings Lyric's window forward.
//
// This is NOT the System Media Transport Controls (SMTC: the lock-screen card and
// the volume-flyout "now playing" tile): those need the WinRT headers, see
// docs/adr/0007-os-media-integration.md.

#ifdef _WIN32

#include "OsMediaBackend.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace lyric::ui {

namespace {

constexpr int kIdPlayPause = 1;
constexpr int kIdNext = 2;
constexpr int kIdPrevious = 3;
constexpr int kIdStop = 4;
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr ULONGLONG kMinMillisBetweenPopups = 3000;
constexpr wchar_t kClassName[] = L"LyricMediaKeysWindow";

/// UTF-8 -> UTF-16, cut to at most `maxChars` UTF-16 units (a fixed-size Win32 buffer
/// must never overflow; a cut never splits a surrogate pair).
std::wstring widen(const std::string& utf8, std::size_t maxChars) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    if (wide.size() > maxChars) {
        wide.resize(maxChars);
        if (!wide.empty() && wide.back() >= 0xD800 && wide.back() <= 0xDBFF) {
            wide.pop_back();  // a lone high surrogate
        }
    }
    return wide;
}

/// Copies into a fixed buffer, always NUL-terminated.
template <std::size_t N>
void copyInto(wchar_t (&buffer)[N], const std::wstring& text) {
    const std::size_t count = std::min(text.size(), N - 1);
    std::copy_n(text.begin(), count, buffer);
    buffer[count] = L'\0';
}

struct FindWindowState {
    DWORD pid;
    HWND found;
};

BOOL CALLBACK findMainWindow(HWND hwnd, LPARAM lParam) {
    auto* state = reinterpret_cast<FindWindowState*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    // The first visible, un-owned, titled window of this process is Lyric's main window
    // (the hidden helper window and the video overlay have no title bar / are owned).
    if (pid == state->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr &&
        (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
        state->found = hwnd;
        return FALSE;
    }
    return TRUE;
}

void raiseMainWindow() {
    FindWindowState state{GetCurrentProcessId(), nullptr};
    EnumWindows(&findMainWindow, reinterpret_cast<LPARAM>(&state));
    if (state.found) {
        if (IsIconic(state.found)) {
            ShowWindow(state.found, SW_RESTORE);
        }
        SetForegroundWindow(state.found);
    }
}

bool lyricIsForeground() {
    HWND foreground = GetForegroundWindow();
    if (!foreground) {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    return pid == GetCurrentProcessId();
}

class WinMediaKeysBackend final : public IOsMediaBackend {
public:
    WinMediaKeysBackend() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &WinMediaKeysBackend::windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);  // already registered by an earlier instance is fine
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        // A hidden top-level window (never shown): unlike a message-only window it can own a
        // notification-area icon and receives "TaskbarCreated" after Explorer restarts.
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"Lyric media keys", WS_POPUP, 0, 0, 0, 0, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), this);
        if (!window_) {
            return;
        }
        // The window procedure is reached through the pointer stored at creation.
        registered_ += RegisterHotKey(window_, kIdPlayPause, 0, VK_MEDIA_PLAY_PAUSE) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdNext, 0, VK_MEDIA_NEXT_TRACK) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdPrevious, 0, VK_MEDIA_PREV_TRACK) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdStop, 0, VK_MEDIA_STOP) ? 1 : 0;

        // The icon embedded by assets/lyric.rc; the stock application icon if the build had no
        // resource compiler.
        icon_ = LoadIconW(GetModuleHandleW(nullptr), L"IDI_ICON1");
        if (!icon_) {
            icon_ = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));  // IDI_APPLICATION
        }
        addTrayIcon();
    }

    ~WinMediaKeysBackend() override {
        if (window_) {
            removeTrayIcon();
            for (int id : {kIdPlayPause, kIdNext, kIdPrevious, kIdStop}) {
                UnregisterHotKey(window_, id);
            }
            DestroyWindow(window_);
        }
    }

    std::string name() const override { return "Media keys"; }
    bool active() const override { return registered_ > 0; }
    std::string description() const override {
        const std::string popups = trayAdded_ ? " Pop-up when the track changes while Lyric is in the background."
                                              : " The notification-area icon could not be created.";
        if (registered_ == 0) {
            return "Media keys could not be registered (another program may be using them)." + popups;
        }
        if (registered_ < 4) {
            return "Some media keys are taken by another program; the others work." + popups +
                   " No lock-screen card (needs SMTC).";
        }
        return "Play/pause, next, previous and stop keys, including headset buttons." + popups +
               " No lock-screen card or volume-flyout tile (needs SMTC).";
    }

    void setCommandHandler(CommandHandler handler) override { handler_ = std::move(handler); }
    void setPositionProvider(PositionProvider) override {}

    void update(const MediaState& state) override {
        if (!window_ || !trayAdded_) {
            return;
        }
        const bool trackChanged = state.hasTrack && state.trackId != lastTrackId_;
        lastTrackId_ = state.hasTrack ? state.trackId : std::string();

        NOTIFYICONDATAW data = baseData();
        data.uFlags = NIF_TIP | NIF_SHOWTIP;
        std::wstring tip = L"Lyric";
        if (state.hasTrack && !state.title.empty()) {
            tip = widen(state.title, 80);
            if (!state.artist.empty()) {
                tip += L" \u2014 " + widen(state.artist, 40);
            }
        }
        copyInto(data.szTip, tip);

        // A pop-up only for a track that is actually playing, only while another program has
        // the focus (while Lyric is in front the title is already on screen), and not in a burst
        // (skipping through tracks quickly would otherwise stack pop-ups).
        if (trackChanged && state.playing && !lyricIsForeground()) {
            const ULONGLONG now = GetTickCount64();
            if (now - lastPopupAt_ >= kMinMillisBetweenPopups || lastPopupAt_ == 0) {
                lastPopupAt_ = now;
                data.uFlags |= NIF_INFO;
                data.dwInfoFlags = NIIF_USER | NIIF_NOSOUND;
                data.hBalloonIcon = icon_;
                copyInto(data.szInfoTitle, widen(state.title.empty() ? std::string("Now playing") : state.title, 63));
                std::string line = state.artist;
                if (!state.album.empty()) {
                    line += line.empty() ? state.album : " \u2014 " + state.album;
                }
                copyInto(data.szInfo, widen(line.empty() ? std::string("Now playing in Lyric") : line, 255));
            }
        }
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }

private:
    NOTIFYICONDATAW baseData() const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window_;
        data.uID = kTrayId;
        return data;
    }

    void addTrayIcon() {
        NOTIFYICONDATAW data = baseData();
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        data.uCallbackMessage = kTrayMessage;
        data.hIcon = icon_;
        copyInto(data.szTip, L"Lyric");
        trayAdded_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
        if (trayAdded_) {
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        }
    }

    void removeTrayIcon() {
        if (trayAdded_) {
            NOTIFYICONDATAW data = baseData();
            Shell_NotifyIconW(NIM_DELETE, &data);
            trayAdded_ = false;
        }
    }

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        auto* self = reinterpret_cast<WinMediaKeysBackend*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && message == WM_HOTKEY) {
            if (self->handler_) {
                MediaCommand command;
                switch (static_cast<int>(wParam)) {
                    case kIdPlayPause: command.kind = MediaCommandKind::PlayPause; break;
                    case kIdNext: command.kind = MediaCommandKind::Next; break;
                    case kIdPrevious: command.kind = MediaCommandKind::Previous; break;
                    case kIdStop: command.kind = MediaCommandKind::Stop; break;
                    default: return 0;
                }
                self->handler_(command);
            }
            return 0;
        }
        if (self && message == kTrayMessage) {
            // NOTIFYICON_VERSION_4: the mouse/keyboard event is in the low word of lParam.
            const UINT event = LOWORD(static_cast<DWORD>(lParam));
            if (event == WM_LBUTTONUP || event == NIN_SELECT || event == NIN_BALLOONUSERCLICK) {
                raiseMainWindow();
            }
            return 0;
        }
        if (self && self->taskbarCreated_ != 0 && message == self->taskbarCreated_) {
            // Explorer restarted: its notification area is empty again.
            self->trayAdded_ = false;
            self->addTrayIcon();
            return 0;
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    UINT taskbarCreated_ = 0;
    int registered_ = 0;
    bool trayAdded_ = false;
    std::string lastTrackId_;
    ULONGLONG lastPopupAt_ = 0;
    CommandHandler handler_;
};

} // namespace

std::unique_ptr<IOsMediaBackend> createWindowsMediaKeysBackend() {
    return std::make_unique<WinMediaKeysBackend>();
}

} // namespace lyric::ui

#endif // _WIN32
