#pragma once

#include <cmath>
#include <complex>
#include <numbers>

namespace lyric::core {

/// Coefficients of one second-order IIR section (RBJ cookbook forms), normalised so a0 = 1. Plain data: filters
/// are DESIGNED on a control thread (or once per audio block) and then run by BiquadRunner.
struct BiquadCoeffs {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;

    bool isIdentity() const { return b0 == 1.0 && b1 == 0.0 && b2 == 0.0 && a1 == 0.0 && a2 == 0.0; }

    static BiquadCoeffs identity() { return {}; }

    /// Bell (peaking) filter: `gainDb` at `hz`, `q` sets the width.
    static BiquadCoeffs peaking(double sampleRate, double hz, double q, double gainDb) {
        if (gainDb == 0.0) {
            return identity();
        }
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * std::numbers::pi * hz / sampleRate;
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cw = std::cos(w0);
        const double a0 = 1.0 + alpha / A;
        BiquadCoeffs c;
        c.b0 = (1.0 + alpha * A) / a0;
        c.b1 = (-2.0 * cw) / a0;
        c.b2 = (1.0 - alpha * A) / a0;
        c.a1 = (-2.0 * cw) / a0;
        c.a2 = (1.0 - alpha / A) / a0;
        return c;
    }

    /// Low shelf: `gainDb` below `hz`, flat above. `slope` 1.0 is the steepest monotonic shelf.
    static BiquadCoeffs lowShelf(double sampleRate, double hz, double gainDb, double slope = 0.8) {
        if (gainDb == 0.0) {
            return identity();
        }
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * std::numbers::pi * hz / sampleRate;
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        const double alpha = sw / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double beta = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) + (A - 1.0) * cw + beta;
        BiquadCoeffs c;
        c.b0 = A * ((A + 1.0) - (A - 1.0) * cw + beta) / a0;
        c.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw) / a0;
        c.b2 = A * ((A + 1.0) - (A - 1.0) * cw - beta) / a0;
        c.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw) / a0;
        c.a2 = ((A + 1.0) + (A - 1.0) * cw - beta) / a0;
        return c;
    }

    /// Second-order high-pass (Butterworth for q = 1/sqrt(2)).
    static BiquadCoeffs highpass(double sampleRate, double hz, double q = 0.70710678) {
        const double w0 = 2.0 * std::numbers::pi * hz / sampleRate;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        BiquadCoeffs c;
        c.b0 = (1.0 + cw) / 2.0 / a0;
        c.b1 = -(1.0 + cw) / a0;
        c.b2 = (1.0 + cw) / 2.0 / a0;
        c.a1 = -2.0 * cw / a0;
        c.a2 = (1.0 - alpha) / a0;
        return c;
    }

    /// Magnitude of the response at `hz`, in dB.
    double magnitudeDb(double sampleRate, double hz) const {
        const double w = 2.0 * std::numbers::pi * hz / sampleRate;
        const std::complex<double> z1 = std::polar(1.0, -w);
        const std::complex<double> z2 = z1 * z1;
        const std::complex<double> num = b0 + b1 * z1 + b2 * z2;
        const std::complex<double> den = 1.0 + a1 * z1 + a2 * z2;
        const double mag = std::abs(num) / std::max(1e-30, std::abs(den));
        return 20.0 * std::log10(std::max(1e-30, mag));
    }
};

/// The running state of one section for one channel (transposed direct form II: well behaved in double).
struct BiquadState {
    double z1 = 0.0, z2 = 0.0;

    void reset() { z1 = z2 = 0.0; }

    /// Filters `count` samples spaced `stride` apart, in place.
    void run(const BiquadCoeffs& c, float* data, int count, int stride) {
        double s1 = z1;
        double s2 = z2;
        for (int i = 0; i < count; ++i) {
            const double x = static_cast<double>(data[static_cast<std::ptrdiff_t>(i) * stride]);
            const double y = c.b0 * x + s1;
            s1 = c.b1 * x - c.a1 * y + s2;
            s2 = c.b2 * x - c.a2 * y;
            data[static_cast<std::ptrdiff_t>(i) * stride] = static_cast<float>(y);
        }
        // Flush denormals: a decaying tail must not slow the filter down to a crawl.
        z1 = std::abs(s1) < 1e-25 ? 0.0 : s1;
        z2 = std::abs(s2) < 1e-25 ? 0.0 : s2;
    }
};

}  // namespace lyric::core
