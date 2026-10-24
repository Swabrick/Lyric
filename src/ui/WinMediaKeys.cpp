// Windows media keys. Keyboards' media keys and most Bluetooth headsets' play /
// pause / next / previous buttons arrive as the "media" virtual keys; registering
// them as hot keys on a hidden message-only window makes them work while Lyric is
// in the background too.
//
// This is NOT the System Media Transport Controls (SMTC: the lock-screen card and
// the volume-flyout "now playing" tile): those need the WinRT headers, see
// docs/adr/0007-os-media-integration.md.

#ifdef _WIN32

#include "OsMediaBackend.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>
#include <utility>

namespace lyric::ui {

namespace {

constexpr int kIdPlayPause = 1;
constexpr int kIdNext = 2;
constexpr int kIdPrevious = 3;
constexpr int kIdStop = 4;
constexpr wchar_t kClassName[] = L"LyricMediaKeysWindow";

class WinMediaKeysBackend final : public IOsMediaBackend {
public:
    WinMediaKeysBackend() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &WinMediaKeysBackend::windowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);  // already registered by an earlier instance is fine
        window_ = CreateWindowExW(0, kClassName, L"Lyric media keys", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                  GetModuleHandleW(nullptr), this);
        if (!window_) {
            return;
        }
        // The window procedure is reached through the pointer stored at creation.
        registered_ += RegisterHotKey(window_, kIdPlayPause, 0, VK_MEDIA_PLAY_PAUSE) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdNext, 0, VK_MEDIA_NEXT_TRACK) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdPrevious, 0, VK_MEDIA_PREV_TRACK) ? 1 : 0;
        registered_ += RegisterHotKey(window_, kIdStop, 0, VK_MEDIA_STOP) ? 1 : 0;
    }

    ~WinMediaKeysBackend() override {
        if (window_) {
            for (int id : {kIdPlayPause, kIdNext, kIdPrevious, kIdStop}) {
                UnregisterHotKey(window_, id);
            }
            DestroyWindow(window_);
        }
    }

    std::string name() const override { return "Media keys"; }
    bool active() const override { return registered_ > 0; }
    std::string description() const override {
        if (registered_ == 0) {
            return "Media keys could not be registered (another program may be using them).";
        }
        if (registered_ < 4) {
            return "Some media keys are taken by another program; the others work. "
                   "No lock-screen card (needs SMTC).";
        }
        return "Play/pause, next, previous and stop keys, including headset buttons. "
               "No lock-screen card or volume-flyout tile (needs SMTC).";
    }

    void setCommandHandler(CommandHandler handler) override { handler_ = std::move(handler); }
    void setPositionProvider(PositionProvider) override {}
    void update(const MediaState&) override {}  // the media keys have nothing to display

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        } else if (message == WM_HOTKEY) {
            auto* self = reinterpret_cast<WinMediaKeysBackend*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (self && self->handler_) {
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
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    HWND window_ = nullptr;
    int registered_ = 0;
    CommandHandler handler_;
};

} // namespace

std::unique_ptr<IOsMediaBackend> createWindowsMediaKeysBackend() {
    return std::make_unique<WinMediaKeysBackend>();
}

} // namespace lyric::ui

#endif // _WIN32
