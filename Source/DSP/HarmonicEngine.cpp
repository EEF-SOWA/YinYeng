#include "DSP/HarmonicEngine.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// Match the original 0.9995 pole at 48 kHz while preserving the same time
// response at every supported sample rate.
constexpr float kDcBlockTimeMs = 41.66f;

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
    dcBlockCoefficient = onePoleCoefficient(sampleRate, kDcBlockTimeMs);
    envelopeAttackCoefficient = onePoleCoefficient(sampleRate, kEnvelopeAttackMs);
    envelopeReleaseCoefficient = onePoleCoefficient(sampleRate, kEnvelopeReleaseMs);
    for (auto& stage : analogEvenStages)
        stage.prepare(sampleRate);
    reset();
}

void HarmonicEngine::reset() noexcept {
    for (auto& state : channels)
        state = ChannelState{};
    for (auto& stage : analogEvenStages)
        stage.reset();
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
    const auto coefficient = rectified > state.envelope
        ? envelopeAttackCoefficient
        : envelopeReleaseCoefficient;
    state.envelope = coefficient * state.envelope + (1.0f - coefficient) * rectified;

    // Bounded drive keeps the waveshaper stable for any finite input,
    // including the extreme-magnitude safety test in DSPTests.cpp.
    // Keep the hottest two-macro setting below hard tanh saturation for
    // normalised programme material. The previous 7x maximum drive flattened
    // x so early that its even residual collapsed again at high input levels.
    constexpr float kDrivePerMacro = 1.25f;
    const auto driveAmount = 1.0f + kDrivePerMacro * (yinMacro + yangMacro);
    const auto x = std::tanh(input * driveAmount);
    const auto x2 = x * x;

    // Use odd residual powers without a linear term. Raw Chebyshev T3/T5
    // polynomials contain large +/-x terms; after the input tanh is driven,
    // those terms can cancel the dry fundamental at medium levels and make
    // perceived distortion decrease again as the input gets louder. Cubic
    // and quintic residuals keep the YIN path bounded and odd-symmetric while
    // making harmonic density track input level predictably.
    const auto odd3 = x * x2;
    const auto odd5 = odd3 * x2;
    // Remove the constant terms analytically so the even branch has an exact
    // zero output for digital silence, including immediately after reset.
    const auto even2 = 2.0f * x2;
    const auto even4 = 8.0f * x2 * x2 - 8.0f * x2;

    // Weight higher orders less so the character stays musical rather than
    // fizzy as the macro approaches 1.0, and scale by the program envelope so
    // quiet passages are not driven as hard as loud ones.
    const auto programWeight = 0.35f + 0.65f * std::min(state.envelope * 3.0f, 1.0f);
    const auto oddDelta = yinMacro * programWeight * (0.75f * odd3 + 0.25f * odd5);
    const auto polynomialEven = 0.75f * even2 + 0.25f * even4;
    const auto circuitEven = yangMacro > 0.0f
        ? analogEvenStages[static_cast<std::size_t>(channel)].process(x)
        : 0.0f;
    constexpr float kCircuitBlend = 0.25f;
    const auto evenDelta = yangMacro * programWeight
                         * ((1.0f - kCircuitBlend) * polynomialEven
                            + kCircuitBlend * circuitEven);

    // DC-block each path independently. Even-order content can still have a
    // non-zero program-dependent mean, despite being centered at x = 0.
    state.dcOdd = dcBlockCoefficient * state.dcOdd + (1.0f - dcBlockCoefficient) * oddDelta;
    state.dcEven = dcBlockCoefficient * state.dcEven + (1.0f - dcBlockCoefficient) * evenDelta;
    const auto blockedOdd = oddDelta - state.dcOdd;
    const auto blockedEven = evenDelta - state.dcEven;

    // Fixed makeup so the two macros feel comparable in level; presence gain
    // is applied later in the processor's mix stage, not here.
    constexpr float kResidualGain = 0.6f;
    return input + kResidualGain * (blockedOdd + blockedEven);
}

} // namespace yinyeng
