#pragma once

#include <cstddef>
#include <vector>

namespace lyric::visual {

/// Fits `bars` (any count, values 0..1) onto exactly `outCount` display bars.
/// Fewer display bars than input: each takes the MAXIMUM of the bars it
/// covers (so a peak never disappears). More display bars than input: values
/// are linearly interpolated. Used to draw the same spectrum at any width.
std::vector<float> resampleBars(const std::vector<float>& bars, std::size_t outCount);

/// Smooths bar heights over time: a bar jumps up at once (attack) and falls
/// back gradually (release), which is what makes a spectrum look fluid
/// rather than flickery. `release` is the fraction of the gap closed per call.
class BarSmoother {
public:
    explicit BarSmoother(float release = 0.25f) : release_(release) {}
    const std::vector<float>& apply(const std::vector<float>& target);
    void reset() { heights_.clear(); }

private:
    float release_;
    std::vector<float> heights_;
};

} // namespace lyric::visual
