#include "GlassController.hpp"

#include <QtGlobal>

#ifdef _WIN32
#include <windows.h>
#endif

namespace lyric::ui {

#ifdef _WIN32
namespace {

// Defined here because older MinGW headers do not have them.
constexpr DWORD kUseImmersiveDarkModeOld = 19;  // Windows 10 1809 - 1903
constexpr DWORD kUseImmersiveDarkMode = 20;
constexpr DWORD kSystemBackdropType = 38;       // Windows 11 22H2+
constexpr DWORD kMicaEffect = 1029;             // Windows 11 21H2 (undocumented)
constexpr int kBackdropNone = 1;
constexpr int kBackdropMica = 2;
constexpr int kBackdropAcrylic = 3;

struct Margins {
    int left, right, top, bottom;
};

using SetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using ExtendFrameFn = HRESULT(WINAPI*)(HWND, const Margins*);

struct Dwm {
    SetWindowAttributeFn setAttribute = nullptr;
    ExtendFrameFn extendFrame = nullptr;
    Dwm() {
        if (HMODULE lib = LoadLibraryW(L"dwmapi.dll")) {
            setAttribute = reinterpret_cast<SetWindowAttributeFn>(GetProcAddress(lib, "DwmSetWindowAttribute"));
            extendFrame = reinterpret_cast<ExtendFrameFn>(GetProcAddress(lib, "DwmExtendFrameIntoClientArea"));
        }
    }
};

const Dwm& dwm() {
    static const Dwm instance;
    return instance;
}

} // namespace
#endif

unsigned GlassController::detectBuildNumber() {
#ifdef _WIN32
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        if (auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) {
            OSVERSIONINFOW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (fn(&info) == 0 && info.dwMajorVersion >= 10) {
                return static_cast<unsigned>(info.dwBuildNumber);
            }
        }
    }
#endif
    return 0;
}

GlassController::GlassController(unsigned buildNumber, QObject* parent)
    : QObject(parent), build_(buildNumber != 0 ? buildNumber : detectBuildNumber()) {
    caps_ = glassCapabilitiesForBuild(build_);
}

bool GlassController::blurAvailable() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return true;
#else
    return false;
#endif
}

QString GlassController::platformNote() const {
#ifdef _WIN32
    if (caps_.acrylic) {
        return tr("Windows 11: Mica and Acrylic are available.");
    }
    if (caps_.mica) {
        return tr("Windows 11 (21H2): Mica is available; Acrylic needs 22H2.");
    }
    return tr("This Windows version has no Mica or Acrylic; the window stays solid (the title bar is still dark).");
#else
    return tr("Window materials are only available on Windows 11.");
#endif
}

void GlassController::attach(QQuickWindow* window) {
    window_ = window;
    apply();
}

void GlassController::setMode(const QString& requested) {
    const QString effective = effectiveGlassMode(requested, caps_);
    if (effective == mode_) {
        return;
    }
    mode_ = effective;
    apply();
    emit modeChanged();
}

void GlassController::apply() {
#ifdef _WIN32
    if (!window_ || !dwm().setAttribute) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(window_->winId());
    if (!hwnd) {
        return;
    }
    if (caps_.darkTitleBar) {
        const BOOL dark = TRUE;
        if (FAILED(dwm().setAttribute(hwnd, kUseImmersiveDarkMode, &dark, sizeof(dark)))) {
            dwm().setAttribute(hwnd, kUseImmersiveDarkModeOld, &dark, sizeof(dark));
        }
    }
    if (!caps_.any()) {
        return;
    }
    const bool translucent = active();
    // Translucent pixels of the window show the backdrop (Main.qml makes its own colour transparent for that).
    if (dwm().extendFrame) {
        const Margins margins = translucent ? Margins{-1, -1, -1, -1} : Margins{0, 0, 0, 0};
        dwm().extendFrame(hwnd, &margins);
    }
    if (caps_.oldMicaAttribute) {
        const BOOL on = mode_ == QLatin1String("mica") ? TRUE : FALSE;
        dwm().setAttribute(hwnd, kMicaEffect, &on, sizeof(on));
    } else {
        const int type = mode_ == QLatin1String("mica") ? kBackdropMica
                         : mode_ == QLatin1String("acrylic") ? kBackdropAcrylic : kBackdropNone;
        dwm().setAttribute(hwnd, kSystemBackdropType, &type, sizeof(type));
    }
#endif
}

} // namespace lyric::ui
