#pragma once

// Private to lyric_core (not in include/): a small radix-2 FFT used by the
// tempo and key analysers. Kept dependency-free on purpose so the audio
// core does not need FFTW (the visualiser in lyric_visual uses that).

#include <complex>
#include <cstddef>
#include <vector>

namespace lyric::core::detail {

class Fft {
public:
    /// `size` must be a power of two (>= 2).
    explicit Fft(std::size_t size);

    std::size_t size() const { return size_; }

    /// In-place forward transform of exactly size() complex values.
    void forward(std::complex<double>* data) const;

private:
    std::size_t size_;
    std::vector<std::size_t> bitReversed_;
    std::vector<std::complex<double>> twiddles_;  // e^(-2*pi*i*k/size), k < size/2
};

/// Hann window of the given length.
std::vector<double> makeHannWindow(std::size_t length);

} // namespace lyric::core::detail
