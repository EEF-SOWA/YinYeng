#include "DSP/HarmonicEngine.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// One-pole DC blocker coefficient; removes the constant bias each Chebyshev
// residual introduces without a static compile-time subtraction (the
// pre-computed zero-input constants above already remove most of it, this
// mops up any residual level dependence).
constexpr float kDcBlockCoefficient = 0.9995f;

// Fast/slow envelope time constants used to make the harmonic density track
// program level rather than applying a fixed, level-independent gain.
constexpr float kEnvelopeAttackMs = 2.0f;
constexpr float kEnvelopeReleaseMs = 80.0f;

float onePoleCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return std::exp(-1.0f / (static_cast<float>(sampleRate) * timeSeconds));
}
}

void HarmonicEngine::prepare(double newSampleRate) noexcept {
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void HarmonicEngine::reset() noexcept {
    for (auto& state : channels)
        state = ChannelState{};
}

void HarmonicEngine::setMacros(float yin, float yang) noexcept {
    yinMacro = std::clamp(yin, 0.0f, 1.0f);
    yangMacro = std::clamp(yang, 0.0f, 1.0f);
}

float HarmonicEngine::process(float input, int channel) noexcept {
    channel = std::clamp(channel, 0, 1);
    auto& state = channels[static_cast<std::size_t>(channel)];

    // Program-dependent drive: louder input drives the waveshaper harder,
    // matching how analog saturation stages become more harmonically rich as
    // level increases, while a fast/slow envelope keeps transients from being
    // over-driven relative to sustained material.
    const auto rectified = std::abs(input);
    const auto attackCoefficient = onePoleCoefficient(sampleRate, kEnvelopeAttackMs);
    const auto releaseCoefficient = onePoleCoefficient(sampleRate, kEnvelopeReleaseMs);
    const auto coefficient = rectified > state.envelope ? attackCoefficient : releaseCoefficient;
    state.envelope = coefficient * state.envelope + (1.0f - coefficient) * rectified;

    // Bounded drive keeps the waveshaper stable for any finite input,
    // including the extreme-magnitude safety test in DSPTests.cpp.
    const auto driveAmount = 1.0f + 3.0f * (yinMacro + yangMacro);
    const auto x = std::tanh(input * driveAmount);
    const auto x2 = x * x;

    // Chebyshev-derived odd/even residual polynomials (normalized to
    // [-1, 1] for |x| <= 1) give the YIN (odd) and YANG (even) paths
    // independent, level-bounded control over harmonic order emphasis. Using
    // two orders per side (3rd/5th, 2nd/4th) avoids a single-order "buzzy"
    // character and lets the macro sweep from subtle to pronounced.
    const auto odd3 = x * (4.0f * x2 - 3.0f);
    const auto odd5 = x * (16.0f * x2 * x2 - 20.0f * x2 + 5.0f);
    const auto even2 = 2.0f * x2 - 1.0f;
    const auto even4 = 8.0f * x2 * x2 - 8.0f * x2 + 1.0f;

    // Weight higher orders less so the character stays musical rather than
    // fizzy as the macro approaches 1.0, and scale by the program envelope so
    // quiet passages are not driven as hard as loud ones.
    const auto programWeight = 0.35f + 0.65f * std::min(state.envelope * 3.0f, 1.0f);
    const auto oddDelta = yinMacro * programWeight * (0.75f * odd3 + 0.25f * odd5);
    const auto evenDelta = yangMacro * programWeight * (0.75f * even2 + 0.25f * even4);

    // DC-block each path independently: even-order terms have a non-zero
    // mean (even2/even4 are both -1 at x = 0) and must not inject a static
    // offset into the output.
    state.dcOdd = kDcBlockCoefficient * state.dcOdd + (1.0f - kDcBlockCoefficient) * oddDelta;
    state.dcEven = kDcBlockCoefficient * state.dcEven + (1.0f - kDcBlockCoefficient) * evenDelta;
    const auto blockedOdd = oddDelta - state.dcOdd;
    const auto blockedEven = evenDelta - state.dcEven;

    // Fixed makeup so the two macros feel comparable in level; presence gain
    // is applied later in the processor's mix stage, not here.
    constexpr float kResidualGain = 0.6f;
    return input + kResidualGain * (blockedOdd + blockedEven);
}

} // namespace yinyeng

