#include "Lyric/visual/BarResampler.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::visual {

std::vector<float> resampleBars(const std::vector<float>& bars, std::size_t outCount) {
    std::vector<float> out(outCount, 0.0f);
    if (bars.empty() || outCount == 0) {
        return out;
    }
    const std::size_t n = bars.size();
    if (outCount <= n) {
        for (std::size_t i = 0; i < outCount; ++i) {
            const std::size_t from = i * n / outCount;
            const std::size_t to = std::max(from + 1, (i + 1) * n / outCount);
            float peak = 0.0f;
            for (std::size_t k = from; k < to && k < n; ++k) {
                peak = std::max(peak, bars[k]);
            }
            out[i] = peak;
        }
        return out;
    }
    for (std::size_t i = 0; i < outCount; ++i) {
        const double position = outCount > 1 ? static_cast<double>(i) * static_cast<double>(n - 1) / static_cast<double>(outCount - 1) : 0.0;
        const std::size_t low = static_cast<std::size_t>(std::floor(position));
        const std::size_t high = std::min(low + 1, n - 1);
        const float t = static_cast<float>(position - static_cast<double>(low));
        out[i] = bars[low] * (1.0f - t) + bars[high] * t;
    }
    return out;
}

const std::vector<float>& BarSmoother::apply(const std::vector<float>& target) {
    if (heights_.size() != target.size()) {
        heights_.assign(target.size(), 0.0f);
    }
    for (std::size_t i = 0; i < target.size(); ++i) {
        const float goal = std::clamp(target[i], 0.0f, 1.0f);
        heights_[i] = goal >= heights_[i] ? goal : heights_[i] + (goal - heights_[i]) * release_;
    }
    return heights_;
}

} // namespace lyric::visual
