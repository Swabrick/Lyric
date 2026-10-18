#pragma once

#include <cstdint>

namespace lyric::core {

/// Decides when the app has been "idle long enough" to show the audio-reactive
/// canvas: no user input for `timeoutSeconds` while music is playing. Pure
/// logic driven by a caller-supplied clock, so the rules are unit-testable.
///
/// Once idle it stays idle until input arrives (or playback stops), so the
/// canvas cannot flicker.
class IdleTimer {
public:
    /// 0 (or less) disables the idle canvas.
    void setTimeoutSeconds(double seconds) { timeoutMs_ = seconds <= 0.0 ? 0 : static_cast<std::int64_t>(seconds * 1000.0); }
    double timeoutSeconds() const { return static_cast<double>(timeoutMs_) / 1000.0; }

    /// Any key press, mouse move/click or wheel turn.
    void input(std::int64_t nowMs) {
        lastInputMs_ = nowMs;
        idle_ = false;
    }

    /// Call regularly (a few times a second). Returns true while idle.
    bool update(std::int64_t nowMs, bool playing) {
        if (timeoutMs_ == 0 || !playing) {
            idle_ = false;
            lastInputMs_ = nowMs;  // the countdown starts when playback does
            return false;
        }
        if (!idle_ && nowMs - lastInputMs_ >= timeoutMs_) {
            idle_ = true;
        }
        return idle_;
    }

    bool idle() const { return idle_; }

private:
    std::int64_t timeoutMs_ = 20000;
    std::int64_t lastInputMs_ = 0;
    bool idle_ = false;
};

} // namespace lyric::core
