#include "Fft.hpp"

#include <cmath>
#include <numbers>
#include <utility>

namespace lyric::core::detail {

Fft::Fft(std::size_t size) : size_(size), bitReversed_(size), twiddles_(size / 2) {
    std::size_t bits = 0;
    while ((std::size_t{1} << bits) < size) {
        ++bits;
    }

    for (std::size_t i = 0; i < size; ++i) {
        std::size_t reversed = 0;
        for (std::size_t b = 0; b < bits; ++b) {
            if (i & (std::size_t{1} << b)) {
                reversed |= std::size_t{1} << (bits - 1 - b);
            }
        }
        bitReversed_[i] = reversed;
    }

    for (std::size_t k = 0; k < size / 2; ++k) {
        const double angle = -2.0 * std::numbers::pi * static_cast<double>(k) / static_cast<double>(size);
        twiddles_[k] = {std::cos(angle), std::sin(angle)};
    }
}

void Fft::forward(std::complex<double>* data) const {
    for (std::size_t i = 0; i < size_; ++i) {
        if (i < bitReversed_[i]) {
            std::swap(data[i], data[bitReversed_[i]]);
        }
    }

    // Iterative butterflies: combine pairs, then groups of 4, 8, ... size.
    for (std::size_t half = 1; half < size_; half *= 2) {
        const std::size_t step = size_ / (half * 2);
        for (std::size_t start = 0; start < size_; start += half * 2) {
            for (std::size_t k = 0; k < half; ++k) {
                const std::complex<double> t = twiddles_[k * step] * data[start + k + half];
                data[start + k + half] = data[start + k] - t;
                data[start + k] += t;
            }
        }
    }
}

std::vector<double> makeHannWindow(std::size_t length) {
    std::vector<double> window(length);
    for (std::size_t i = 0; i < length; ++i) {
        window[i] = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * static_cast<double>(i) /
                                          static_cast<double>(length)));
    }
    return window;
}

} // namespace lyric::core::detail
