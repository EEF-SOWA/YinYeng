#pragma once

#include "DSP/AnalogEvenStage.h"

#include <cstdint>

namespace yinyeng {

// HarmonicEngine generates program-dependent odd (YIN) and even (YANG)
// harmonic content from bounded polynomial and WDF residual models for ONE
// channel. The processor owns one instance per channel, so all state is
// per-instance: there is no channel index and no unused second slot.
// It is allocation-free with fixed per-sample work, so it is safe to call
// from an audio callback.
class HarmonicEngine {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // macros are expected to already be normalized to [0, 1].
    void setMacros(float yin, float yang) noexcept;

    float process(float input) noexcept;

    // Circuit-tolerance detune for this engine's YANG path. The processor
    // applies it to the right-channel engine only, so channel 0 keeps the
    // reference component values and mono renders stay bit-identical.
    void setComponentTolerance(float factor) noexcept;

    // Antiderivative antialiasing for the analytic YIN/YANG polynomial
    // residuals. The WDF circuit residual keeps its direct evaluation path.
    void setAntialiasing(bool enable) noexcept;

    // Second-order ADAA for the polynomial residuals (on by default).
    // When disabled the residuals use the first-order estimate only;
    // drive-domain tanh antialiasing is unaffected either way.
    void setAdaa2Enabled(bool enable) noexcept;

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
        // YANG circuit-network state. The WDF diode is fed through a
        // coupling-capacitor high-pass, then a rectified grid-charge memory
        // compresses the drive. The circuit residual finally sees a plate/load
        // pole. These states are advanced once per input sample, outside the
        // even-symmetry probe inside AnalogEvenStage.
        float circuitCoupling = 0.0f;
        float circuitGridCharge = 0.0f;
        float circuitPlateLoad = 0.0f;
    };

    ChannelState state{};
    AnalogEvenStage analogEvenStage{};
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
    // YANG circuit-network coefficients, precomputed in prepare().
    float circuitCouplingCoefficient = 0.0f;
    float circuitPlateLoadCoefficient = 0.0f;
    float circuitGridAttackCoefficient = 0.0f;
    float circuitGridReleaseCoefficient = 0.0f;

    // First-order antiderivative antialiasing (ADAA) state for the odd and
    // even polynomial residuals. Zero on reset keeps renders deterministic
    // regardless of host block size.
    struct AdaaState {
        float lastInput = 0.0f;
    };
    // The polynomial residuals run second-order ADAA: the three-point
    // divided difference amplifies rounding error, so the two input
    // history samples are kept in double (conditioning, not luxury).
    struct Adaa2State {
        double x0 = 0.0;
        double x1 = 0.0;
    };
    struct AdaaPair {
        Adaa2State odd;
        Adaa2State even;
        // Wave 3 triode push-pull saturation residual shares the same
        // first-order antialiasing treatment.
        AdaaState triode;
        // Drive-domain ADAA-1 for the tanh saturation feeding each shaper:
        // the tanh itself is a nonlinearity and folds harmonics when evaluated
        // directly, so its output is interval-averaged like the residuals.
        AdaaState driveOdd;
        AdaaState driveEven;
        AdaaState driveCircuit;
    };
    AdaaPair adaa{};
    bool antialias = true;
    bool adaa2Enabled = true;

    // Deterministic thermal drift of the YANG operating point. Real valve
    // stages wander slowly with temperature; UAD-class emulations reproduce
    // this per the literature. Two incommensurate slow sinusoids keep every
    // render reproducible (no RNG) while avoiding an audible periodicity.
    // The drift scales the drive factor only, so digital silence stays
    // bit-silent (tanh(0 * drive) == 0). Each engine instance owns its
    // counter; the processor advances every engine exactly once per sample
    // from the same reset point, so the drift stays common-mode across
    // channels and the per-channel difference stays owned by the
    // component-tolerance detune.
    std::uint64_t driftSampleIndex = 0;
    void advanceDrift() noexcept;

    // Shared ADAA evaluation: falls back to the direct residual when the
    // input step is too small to divide by safely.
    float antialiasAdaa(AdaaState& state, float x1, float fallback,
                        float (*antiderivative)(float)) noexcept;

    // ADAA-2 evaluation for the polynomial residuals: the second
    // antiderivative's three-point divided difference, computed in double.
    // The three-sample window can cross a turning point, where that divided
    // difference is ill-conditioned; such a window is answered with a
    // centroid evaluation of the residual (the updated eon_dsp formulation,
    // vendored under third_party/eon_dsp) instead of the raw direct residual,
    // so alias suppression does not switch off exactly where the shaper curve
    // is flattest. An estimate outside the residual's output bound is still
    // rejected as numerical error by definition — the residuals are bounded
    // by construction.
    float antialiasResidual(Adaa2State& state, float x2, float fallback,
                            double (*residual)(double),
                            double (*firstAntiderivative)(double),
                            double (*secondAntiderivative)(double)) noexcept;
};

} // namespace yinyeng
