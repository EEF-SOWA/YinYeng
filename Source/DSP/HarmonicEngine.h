#pragma once

#include "DSP/AnalogEvenStage.h"

#include <algorithm>
#include <cmath>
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
    // Inlined: the processor calls this once per engine per sample while the
    // parameter smoothers are running.
    void setMacros(float yin, float yang) noexcept {
        yinMacro = std::clamp(yin, 0.0f, 1.0f);
        yangMacro = std::clamp(yang, 0.0f, 1.0f);
    }

    float process(float input) noexcept { return process(input, input); }
    // evenInput drives the YANG path only, so it can keep low end and attack the YIN path gives up.
    float process(float input, float evenInput) noexcept;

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
    void copyStateFrom(const HarmonicEngine& other) noexcept { state = other.state; }

    // Stereo program linkage. The processor computes ONE program magnitude
    // from both channels and feeds the same value to both engines, so a level
    // difference between left and right cannot split the harmonic density
    // across the pair. The value replaces the magnitude derived from this
    // engine's own input; a negative value restores that per-channel
    // behaviour, which is the standalone/one-channel default.
    // Inlined: the processor calls this once per engine per sample.
    void setLinkedEnvelopeMagnitude(float magnitude) noexcept {
        linkedEnvelopeMagnitude = std::isfinite(magnitude) && magnitude >= 0.0f
            ? magnitude
            : -1.0f;
    }

    // Program-dependent YANG compression gain, computed stereo-linked by the processor.
    void setEvenResidualGain(float gain) noexcept { evenResidualGain = gain; }
    // Mean of tanh over an interval of width span centred on mid: the midpoint
    // value plus its second-order term, tanh'' = -2 tanh (1 - tanh^2), times span^2 / 24.
    static float tanhIntervalMean(float mid, float span) noexcept {
        const auto value = std::tanh(mid);
        return value - value * (1.0f - value * value) * span * span / 12.0f;
    }

    // The drift index process() will use on its next call (advanceDrift
    // increments before the drift is evaluated).
    std::uint64_t nextDriftIndex() const noexcept { return driftSampleIndex + 1; }
    // Keep the drift clock running while the caller skips processing.
    void skipDrift(std::uint64_t samples) noexcept { driftSampleIndex += samples; }

    // Deterministic thermal-drift value for one sample index at sampleRate.
    // The periods are physical times, so the value is a function of elapsed
    // time, not of the sample count: a quality path that runs at 4x/8x the
    // host rate must not drift 4-8x faster. The one-argument form keeps the
    // 48 kHz reference used by pre-fix renders. The processor evaluates it
    // once per sample and shares it with both engines because stereo channels
    // count from the same reset point.
    static float evaluateDrift(std::uint64_t index, double sampleRate) noexcept;
    static float evaluateDrift(std::uint64_t index) noexcept {
        return evaluateDrift(index, 48000.0);
    }

    // Supply the shared drift value for a specific index. process() trusts it
    // only when it matches this engine's own next index, so a channel whose
    // counter diverged (e.g. skipped during mono processing) still evaluates
    // its own drift exactly as before.
    void supplyDrift(std::uint64_t index, float value) noexcept {
        driftOverrideIndex = index;
        driftOverrideValue = value;
    }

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
        // Peak envelopes for the YIN fundamental-compensation estimate and
        // the odd shaper's curvature: inputPeakEnv tracks the input's fundamental amplitude and
        // oddDriveEnv tracks the post-ADAA xOdd amplitude, so their ratio is
        // the drive path's true gain at the program frequency. in1/in2 are
        // the input delay line feeding the lag-matched subtraction basis.
        float inputPeakEnv = 0.0f;
        float inputPeakSmooth = 0.0f;
        float oddDriveEnv = 0.0f;
        float oddPowerEnv = 0.0f;
        // Calibration for the analytic fundamental predictor: slowly tracks
        // measured/analytic so the fast analytic estimate only leads while
        // the measured power envelope is still catching up (attacks). At
        // steady state it converges to the ratio and the estimate falls back
        // to the measured value, absorbing the drive ADAA window's
        // frequency-dependent attenuation exactly.
        float oddFundCal = 1.0f;
        float in1 = 0.0f;
        float in2 = 0.0f;
        // The odd shaper's curvature one and two samples back: its ADAA-2 window divides by their mean with the current one.
        float oddCurvature1 = 1.5707964f;
        float oddCurvature2 = 1.5707964f;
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
    // Calibration tracker pole for the analytic fundamental estimate,
    // precomputed in prepare().
    float oddFundCalCoefficient = 0.0f;
    float peakSmoothCoefficient = 0.0f;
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
        // The antiderivative evaluated at lastInput on the previous accepted
        // call: each sample only needs the newest endpoint evaluated, the
        // older one is reused verbatim. Cleared whenever lastInput changes
        // without an antiderivative evaluation (rejected step, AA disabled).
        double lastAntiderivative = 0.0;
        bool antiderivativeValid = false;
    };
    // The polynomial residuals run second-order ADAA: the three-point
    // divided difference amplifies rounding error, so the two input
    // history samples are kept in double (conditioning, not luxury).
    struct Adaa2State {
        double x0 = 0.0;
        double x1 = 0.0;
        // Second antiderivatives evaluated at the stored history on the previous
        // main-path call. The next sample needs F2(x1) and F2(x0) again, so
        // only the newest endpoint is evaluated fresh. Cleared on every path
        // that skips an antiderivative evaluation so a stale value is never
        // accepted into the divided difference.
        double f2x0 = 0.0;
        double f2x1 = 0.0;
        bool antiderivativesValid = false;
    };
    struct AdaaPair {
        // YIN arctan shaper (OddOrderShaper's curve), ADAA-2 like the polynomial residuals.
        Adaa2State odd;
        Adaa2State even;
        // The even residual with the hot knee; its own history because its curve is fixed.
        Adaa2State evenHot;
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

    // Program magnitude supplied by the processor for stereo linkage, or
    // negative when this engine derives the magnitude from its own input.
    float linkedEnvelopeMagnitude = -1.0f;
    float evenResidualGain = 1.0f;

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
    // Shared drift supplied by the processor, keyed to the index it was
    // evaluated for; used only when it matches this engine's own counter.
    std::uint64_t driftOverrideIndex = 0;
    float driftOverrideValue = 1.0f;

    // Shared ADAA evaluation: falls back to the direct residual (computed
    // only then) when the input step is too small to divide by safely.
    template <typename Fallback, typename Antiderivative>
    float antialiasAdaa(AdaaState& state, float x1, Fallback fallback,
                        Antiderivative antiderivative) noexcept;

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
    // Advance a residual history without evaluating it; the next evaluation recomputes its cache.
    static float skipResidual(Adaa2State& state, float x) noexcept {
        state.x0 = state.x1;
        state.x1 = x;
        state.antiderivativesValid = false;
        return 0.0f;
    }

    // antiderivatives(t) returns F1 and F2 together, for the fallbacks; secondAntiderivative(t) only F2,
    // for the divided differences. fallback is a callable, evaluated only when used.
    template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
    float antialiasResidual(Adaa2State& state, float x2, Fallback fallback,
                            Residual residual,
                            Antiderivatives antiderivatives,
                            Second secondAntiderivative) noexcept;
};

} // namespace yinyeng
