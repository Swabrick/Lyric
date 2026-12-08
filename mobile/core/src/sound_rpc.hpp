#pragma once

// The sound controls as the app sends them: one JSON request, applied to a small target interface (so the rules
// are testable without audio; lyric_c.cpp implements the target over the real engine).
//
//   {"op":"apply", "eq":[10 numbers in dB], "loudness":"off|balanced|strong|night", "crossfeed":0..3,
//    "crossfadeSeconds":0..12, "mono":true|false, "gapless":true|false}
//
// Every field is optional; only the fields present are applied. Values are clamped into their safe range.
// crossfeed: 0 off, 1 weak, 2 normal, 3 strong.

#include <string>

namespace lyric_mobile {

class ISoundTarget {
public:
    virtual ~ISoundTarget() = default;
    virtual void setEqBand(int band, double gainDb) = 0;
    virtual void setCrossfeed(int preset) = 0;                  // 0 off, 1 weak, 2 normal, 3 strong
    virtual void setLoudness(const std::string& mode) = 0;      // off, balanced, strong, night
    virtual void setCrossfadeSeconds(double seconds) = 0;
    virtual void setMono(bool on) = 0;
    virtual void setGapless(bool on) = 0;
};

constexpr int kEqBands = 10;
constexpr double kEqMaxGainDb = 12.0;
constexpr double kMaxCrossfadeSeconds = 12.0;

/// Applies a request; the answer is {"ok":true} or {"ok":false,"error":"..."}. A refused field applies nothing
/// at all (the request is checked first), so a bad request never leaves the sound half changed.
std::string soundCall(ISoundTarget& target, const std::string& requestJson);

}  // namespace lyric_mobile
