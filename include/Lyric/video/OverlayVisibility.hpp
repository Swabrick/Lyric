#pragma once

#include <cstdint>

namespace lyric::video {

/// When the video controls are shown. They appear on any mouse movement or key
/// press and hide again after a few quiet seconds - but never while the video
/// is paused, the pointer rests on the controls, or a menu is open. While
/// hidden the mouse cursor is hidden too.
///
/// Pure logic, driven by a caller-supplied clock (unit-tested).
class OverlayVisibility {
public:
    void setHideAfterSeconds(double seconds) { hideAfterMs_ = seconds <= 0.0 ? 0 : static_cast<std::int64_t>(seconds * 1000.0); }

    /// The pointer moved or a key was pressed.
    void activity(std::int64_t nowMs) {
        lastActivityMs_ = nowMs;
        visible_ = true;
    }
    void setPaused(bool paused) { paused_ = paused; }
    void setMenuOpen(bool open) { menuOpen_ = open; }
    /// The pointer is over the controls themselves (so they must not vanish under it).
    void setPointerOnControls(bool on) { pointerOnControls_ = on; }

    /// Call a few times a second. Returns whether the controls should be visible.
    bool update(std::int64_t nowMs) {
        if (paused_ || menuOpen_ || pointerOnControls_ || hideAfterMs_ == 0) {
            if (paused_ || menuOpen_ || pointerOnControls_) {
                lastActivityMs_ = nowMs;  // hiding counts from the moment these end
            }
            visible_ = true;
            return true;
        }
        if (visible_ && nowMs - lastActivityMs_ >= hideAfterMs_) {
            visible_ = false;
        }
        return visible_;
    }

    bool visible() const { return visible_; }
    bool cursorVisible() const { return visible_; }

private:
    std::int64_t hideAfterMs_ = 3000;
    std::int64_t lastActivityMs_ = 0;
    bool visible_ = true;
    bool paused_ = false;
    bool menuOpen_ = false;
    bool pointerOnControls_ = false;
};

} // namespace lyric::video
