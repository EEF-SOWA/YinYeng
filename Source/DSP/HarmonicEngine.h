#pragma once

#include "DSP/AnalogEvenStage.h"

#include <array>
#include <cstdint>

namespace yinyeng {

// HarmonicEngine generates program-dependent odd (YIN) and even (YANG)
// harmonic content from bounded polynomial and WDF residual models. It is
// allocation-free with fixed per-sample work, so it is safe to call from an
// audio callback.
class HarmonicEngine {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // macros are expected to already be normalized to [0, 1].
    void setMacros(float yin, float yang) noexcept;

    // channel index selects independent envelope/DC state per channel
    // (0 = left, 1 = right).
    float process(float input, int channel) noexcept;

    // Per-channel circuit-tolerance detune for the YANG path. Channel 0 keeps
    // the reference component values so mono renders stay bit-identical.
    void setComponentTolerance(float factor) noexcept;

    // Antiderivative antialiasing for the analytic YIN/YANG polynomial
    // residuals. The WDF circuit residual keeps its direct evaluation path.
    void setAntialiasing(bool enable) noexcept;

private:
    struct ChannelState {
        float dcOdd = 0.0f;
        float dcEven = 0.0f;
        float envelope = 0.0f;
        // YANG circuit state: slow program follower into the "valve" bias
        // and its glide smoother.
        float yangBias = 0.0f;
        float biasFollower = 0.0f;
        // Wave 3 grid-conduction bias memory: one-sided grid current charges
        // this like the cathode/grid capacitor of a real triode stage.
        float gridBias = 0.0f;
    };

    std::array<ChannelState, 2> channels{};
    std::array<AnalogEvenStage, 2> analogEvenStages{};
    double sampleRate = 48000.0;
    float yinMacro = 0.0f;
    float yangMacro = 0.0f;
    float dcBlockCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
    // YANG bias smoothing coefficients, precomputed in prepare().
    float biasAttackCoefficient = 0.0f;
    float biasReleaseCoefficient = 0.0f;
    float biasGlideCoefficient = 0.0f;
    // Wave 3 triode grid-conduction coefficients, precomputed in prepare().
    float gridAttackCoefficient = 0.0f;
    float gridReleaseCoefficient = 0.0f;

    // First-order antiderivative antialiasing (ADAA) state per channel for
    // the odd and even polynomial residuals. Zero on reset keeps renders
    // deterministic regardless of host block size.
    struct AdaaState {
        float lastInput = 0.0f;
        float lastOutput = 0.0f;
    };
    struct AdaaPair {
        AdaaState odd;
        AdaaState even;
        // Wave 3 triode push-pull saturation residual shares the same
        // first-order antialiasing treatment.
        AdaaState triode;
    };
    std::array<AdaaPair, 2> adaaStates{};
    bool antialias = true;

    // Deterministic thermal drift of the YANG operating point. Real valve
    // stages wander slowly with temperature; UAD-class emulations reproduce
    // this per the literature. Two incommensurate slow sinusoids keep every
    // render reproducible (no RNG) while avoiding an audible periodicity.
    // The drift scales the drive factor only, so digital silence stays
    // bit-silent (tanh(0 * drive) == 0).
    std::uint64_t driftSampleIndex = 0;
    void advanceDrift() noexcept;

    // Shared ADAA evaluation: falls back to the direct residual when the
    // input step is too small to divide by safely.
    float antialiasAdaa(AdaaState& state, float x1, float fallback,
                        float (*antiderivative)(float)) noexcept;
};

} // namespace yinyeng
