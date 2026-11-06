#pragma once

#include <cstddef>
#include <utility>
#include <vector>

namespace lyric::core {

/// Plays audio frames back a little faster or slower than they were recorded (a "pitch fader" like a DJ's):
/// `rate` 1.05 plays 5 % faster, 0.95 plays 5 % slower. Frames in between are interpolated (linear), which
/// is fine for the few per cent that tempo matching needs; the pitch moves with the speed.
///
/// It pulls source frames one at a time from a function you give it, and never loses its place when the
/// source has nothing ready: `next()` just returns false and can be called again.
///
/// Used by the engine to line up the beats of the incoming song with the outgoing one during a transition,
/// then to glide back to the song's own speed.
class VariableSpeedReader {
public:
    explicit VariableSpeedReader(int channels) : channels_(static_cast<std::size_t>(channels < 1 ? 1 : channels)), a_(channels_), b_(channels_), spare_(channels_) {}

    /// Starts reading at the next frame the source gives.
    void start() {
        active_ = true;
        flushing_ = false;
        primed_ = 0;
        pending_ = 0;
        frac_ = 0.0;
    }
    bool active() const { return active_; }
    /// Switches off at once (the source is then read directly from wherever it is).
    void stop() { active_ = false; flushing_ = false; }

    /// After this the next call hands out the frame that follows and the reader switches itself off, so the
    /// caller can go back to reading the source directly with no jump (less than one sample of phase).
    void finish() { flushing_ = true; }

    /// How far (in source frames) the reader has moved since start(); the sum of every rate used.
    double sourceFramesAdvanced() const { return advanced_; }
    void resetAdvanced() { advanced_ = 0.0; }

    /// Writes one output frame. `pull(float* frame)` must fill one source frame and return true, or return
    /// false when none is ready. Returns false if no output could be made yet (call again later).
    template <class Pull>
    bool next(float* out, double rate, Pull&& pull) {
        if (!active_) {
            return false;
        }
        while (primed_ < 2) {  // the two source frames around the playing position
            if (!pull(spare_.data())) {
                return false;
            }
            a_.swap(b_);
            b_ = spare_;
            ++primed_;
        }
        while (pending_ > 0) {
            if (!pull(spare_.data())) {
                return false;
            }
            a_.swap(b_);
            b_ = spare_;
            --pending_;
        }
        if (flushing_) {
            for (std::size_t c = 0; c < channels_; ++c) out[c] = b_[c];
            active_ = false;
            return true;
        }
        const float t = static_cast<float>(frac_);
        for (std::size_t c = 0; c < channels_; ++c) out[c] = a_[c] + (b_[c] - a_[c]) * t;
        frac_ += rate;
        advanced_ += rate;
        const long whole = static_cast<long>(frac_);
        frac_ -= static_cast<double>(whole);
        pending_ += whole;
        return true;
    }

private:
    std::size_t channels_;
    std::vector<float> a_, b_, spare_;
    bool active_ = false;
    bool flushing_ = false;
    int primed_ = 0;
    long pending_ = 0;
    double frac_ = 0.0;
    double advanced_ = 0.0;
};

} // namespace lyric::core
