#pragma once

#include <string_view>

namespace lyric::core {

/// The shapes a transition's two gain curves can take.
enum class EnvelopeType {
    EqualPower,     ///< cos / sin over time: the classic constant-power fade
    EqualGain,      ///< straight lines that sum to 1: for two copies of the same signal (fully correlated)
    Smooth,         ///< equal-power on a smoothstep clock: eases in and out (no abrupt start or end)
    SCurve,         ///< equal-power on a smoother-step clock: a longer, more gradual middle
    HoldThenRelease,///< the outgoing song stays dominant with the incoming one a quiet bed, then a smooth release
    Staged,         ///< the incoming song enters as a restrained bed first (an instrumental runway), then takes over
    Micro,          ///< a very short, click-free equal-power handoff
};

/// A shape plus the numbers it needs. For HoldThenRelease and Staged: `holdFraction` is how much of the transition
/// is spent in the first stage and `bedLevel` the incoming song's amplitude at the end of it.
struct EnvelopeSpec {
    EnvelopeType type = EnvelopeType::EqualPower;
    double holdFraction = 0.6;
    double bedLevel = 0.15;

    static EnvelopeSpec equalPower() { return {EnvelopeType::EqualPower, 0.0, 0.0}; }
    static EnvelopeSpec smooth() { return {EnvelopeType::Smooth, 0.0, 0.0}; }
    static EnvelopeSpec sCurve() { return {EnvelopeType::SCurve, 0.0, 0.0}; }
    static EnvelopeSpec micro() { return {EnvelopeType::Micro, 0.0, 0.0}; }
    static EnvelopeSpec holdThenRelease(double hold = 0.65, double bed = 0.12) { return {EnvelopeType::HoldThenRelease, hold, bed}; }
    static EnvelopeSpec staged(double hold = 0.5, double bed = 0.30) { return {EnvelopeType::Staged, hold, bed}; }
};

struct EnvelopeGains {
    float outgoing = 1.0f;
    float incoming = 0.0f;
};

/// The gains `t` of the way (0..1) through the transition. Always: outgoing 1 / incoming 0 at t = 0 and the
/// reverse at t = 1, outgoing never rises, incoming never falls, and every value is finite.
EnvelopeGains evaluateEnvelope(const EnvelopeSpec& spec, double t);

/// Rescales a pair of gains for two signals whose waveforms correlate by `rho` (0 = unrelated, 1 = the same):
/// the mix then keeps the power of unrelated signals, so a transition between two copies of one thing does not
/// swell by 3 dB and a transition between unrelated things does not dip. Identity at the ends of the transition.
EnvelopeGains correlationCompensated(EnvelopeGains gains, double rho);

const char* envelopeName(EnvelopeType type);

}  // namespace lyric::core
