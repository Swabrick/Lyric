#include "Lyric/core/TransitionEnvelope.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lyric::core {

namespace {

double smoothstep(double t) { return t * t * (3.0 - 2.0 * t); }
double smootherstep(double t) { return t * t * t * (t * (6.0 * t - 15.0) + 10.0); }

EnvelopeGains equalPowerOf(double s) {
    return {static_cast<float>(std::cos(s * std::numbers::pi / 2.0)), static_cast<float>(std::sin(s * std::numbers::pi / 2.0))};
}

}  // namespace

EnvelopeGains evaluateEnvelope(const EnvelopeSpec& spec, double tIn) {
    const double t = std::isfinite(tIn) ? std::clamp(tIn, 0.0, 1.0) : 1.0;
    switch (spec.type) {
    case EnvelopeType::EqualPower:
        return equalPowerOf(t);
    case EnvelopeType::EqualGain:
        return {static_cast<float>(1.0 - t), static_cast<float>(t)};
    case EnvelopeType::Smooth:
    case EnvelopeType::Micro:
        return equalPowerOf(smoothstep(t));
    case EnvelopeType::SCurve:
        return equalPowerOf(smootherstep(t));
    case EnvelopeType::HoldThenRelease:
    case EnvelopeType::Staged: {
        const double hold = std::clamp(spec.holdFraction, 0.05, 0.95);
        const double bed = std::clamp(spec.bedLevel, 0.0, 0.7);
        // The clock value at which the incoming amplitude equals the bed level.
        const double sBed = std::asin(bed) * 2.0 / std::numbers::pi;
        double s;
        if (t < hold) {
            s = sBed * smoothstep(t / hold);                                 // rise to the bed, easing in and out
        } else {
            s = sBed + (1.0 - sBed) * smoothstep((t - hold) / (1.0 - hold)); // then the handoff
        }
        return equalPowerOf(s);
    }
    }
    return equalPowerOf(t);
}

EnvelopeGains correlationCompensated(EnvelopeGains g, double rhoIn) {
    const double rho = std::isfinite(rhoIn) ? std::clamp(rhoIn, 0.0, 1.0) : 0.0;
    if (rho <= 0.0) {
        return g;
    }
    const double o = g.outgoing, i = g.incoming;
    const double power = o * o + i * i;
    const double actual = power + 2.0 * rho * o * i;  // the power of the mix of two signals correlated by rho
    if (actual <= 1e-12) {
        return g;
    }
    const double k = std::sqrt(power / actual);       // bring it back to the power the unrelated case has
    return {static_cast<float>(o * k), static_cast<float>(i * k)};
}

const char* envelopeName(EnvelopeType type) {
    switch (type) {
    case EnvelopeType::EqualPower: return "equal-power";
    case EnvelopeType::EqualGain: return "equal-gain";
    case EnvelopeType::Smooth: return "smooth";
    case EnvelopeType::SCurve: return "s-curve";
    case EnvelopeType::HoldThenRelease: return "hold-then-release";
    case EnvelopeType::Staged: return "staged";
    case EnvelopeType::Micro: return "micro";
    }
    return "equal-power";
}

}  // namespace lyric::core
