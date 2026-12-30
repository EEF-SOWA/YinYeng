#pragma once

#include "DSP/AdaaTables.h"
#include "DSP/AnalogEvenStage.h"
#include "DSP/FastMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#if defined(_MSC_VER)
    #define YINYENG_NOINLINE __declspec(noinline)
#else
    #define YINYENG_NOINLINE __attribute__((noinline))
#endif

namespace yinyeng {

struct DspTestAccess;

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
    void setMacros(float yin, float yang) noexcept {
        const auto clampedYin = std::clamp(yin, 0.0f, 1.0f);
        const auto clampedYang = std::clamp(yang, 0.0f, 1.0f);
        if (std::abs(clampedYin - yinMacro) > 0.0f) {
            yinMacro = clampedYin;
            // Refresh YIN describing-function compensation without perturbing the K-sample linked cadence.
            state.yinControlsDirty = true;
        }
        yangMacro = clampedYang;
    }

    // The quality path skips exact-zero blocks only after the output is below
    // its threshold; clear residual poles so skipped silence cannot carry a tail.
    void clearSkippedSilenceState() noexcept {
        state.evenHotLowpass = 0.0f;
        state.evenHotLowpass2 = 0.0f;
        state.circuitEvenLowpass = 0.0f;
        state.circuitEvenLowpass2 = 0.0f;
    }

    float process(float input) noexcept { return process(input, input); }
    // evenInput drives the YANG path only, so it can keep low end and attack the YIN path gives up.
    float process(float input, float evenInput) noexcept;

    // Hot-path inlined entry point for Processor::processStereo (mono & ramping paths).
    template <bool YinActive, bool YangActive>
    inline float processInline(float input, float evenInput) noexcept;

    // Vectorised stereo hot path: shares linked envelope controls across L/R and
    // evaluates stereo tanh/ADAA-2/triode ops in 2- and 4-lane SIMD.
    template <bool YinActive, bool YangActive>
    static inline void processStereoInline(HarmonicEngine& left, HarmonicEngine& right,
                                           float inputL, float evenInputL,
                                           float inputR, float evenInputR,
                                           float& outL, float& outR) noexcept;

    // Mirrors L's stereo-linked envelope, cadence and interpolation fields onto R once per block
    // so ramping blocks and quality-switch handoffs stay phase-locked across both channels.
    void syncLinkedStateFrom(const HarmonicEngine& other) noexcept {
        state.envPower1 = other.state.envPower1;
        state.envPower2 = other.state.envPower2;
        state.envelope = other.state.envelope;
        state.gridBias = other.state.gridBias;
        state.biasFollower = other.state.biasFollower;
        state.yangBias = other.state.yangBias;
        state.controlHold = other.state.controlHold;
        state.cachedSmoothMag = other.state.cachedSmoothMag;
        state.cachedProgramWeight = other.state.cachedProgramWeight;
        state.cachedOddProgramWeight = other.state.cachedOddProgramWeight;
        state.cachedBiasShift = other.state.cachedBiasShift;
        state.cachedSech2Bias = other.state.cachedSech2Bias;
        state.cachedHotKnee = other.state.cachedHotKnee;
        state.stepProgramWeight = other.state.stepProgramWeight;
        state.stepOddProgramWeight = other.state.stepOddProgramWeight;
        state.stepHotKnee = other.state.stepHotKnee;
        state.controlSeeded = other.state.controlSeeded;
    }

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
    void copyStateFrom(const HarmonicEngine& other) noexcept {
        state = other.state;
        state.controlHold = std::min(state.controlHold, controlInterval);
        state.yinControlsDirty = true;
    }

    // Stereo program linkage. A negative value restores per-channel behaviour.
    void setLinkedEnvelopeMagnitude(float magnitude) noexcept {
        linkedEnvelopeMagnitude = std::isfinite(magnitude) && magnitude >= 0.0f
            ? std::min(magnitude, 1.0e6f)
            : -1.0f;
    }

    // Program-dependent YANG compression gain, computed stereo-linked by the processor.
    void setEvenResidualGain(float gain) noexcept { evenResidualGain = gain; }

    // Mean of tanh over an interval of width span centred on mid: the midpoint
    // value plus its second-order term, tanh'' = -2 tanh (1 - tanh^2), times span^2 / 24.
    static inline float tanhIntervalMean(float mid, float span) noexcept {
        const auto value = fastTanh(mid);
        return value - value * (1.0f - value * value) * span * span * (1.0f / 12.0f);
    }

    // The drift index process() will use on its next call (advanceDrift
    // increments before the drift is evaluated).
    std::uint64_t nextDriftIndex() const noexcept { return driftSampleIndex + 1; }
    // Keep the drift clock running while the caller skips processing.
    void skipDrift(std::uint64_t samples) noexcept { driftSampleIndex += samples; }

    // Deterministic thermal-drift value for one sample index at sampleRate.
    static float evaluateDrift(std::uint64_t index, double sampleRate) noexcept;
    static float evaluateDrift(std::uint64_t index) noexcept {
        return evaluateDrift(index, 48000.0);
    }

    // Supply the shared drift value for a specific index.
    void supplyDrift(std::uint64_t index, float value) noexcept {
        driftOverrideIndex = index;
        driftOverrideValue = value;
    }

private:
    friend struct DspTestAccess;
    struct ChannelState {
        float dcOdd = 0.0f;
        float dcEven = 0.0f;
        float envelope = 0.0f;
        float yangBias = 0.0f;
        float biasFollower = 0.0f;
        float gridBias = 0.0f;
        float circuitCoupling = 0.0f;
        float circuitGridCharge = 0.0f;
        float circuitPlateLoad = 0.0f;
        float prevLoadedCircuit = 0.0f;
        float inputPower1 = 0.0f;
        float inputPower2 = 0.0f;
        float slowPower = 0.0f;
        float transientPeak = 0.0f;
        float envPower1 = 0.0f;
        float envPower2 = 0.0f;
        float oddPowerEnv = 0.0f;
        float evenHotLowpass = 0.0f;
        float evenHotLowpass2 = 0.0f;
        float circuitEvenLowpass = 0.0f;
        float circuitEvenLowpass2 = 0.0f;
        float oddFundCal = 1.0f;
        float in1 = 0.0f;
        float in2 = 0.0f;
        float oddCurvature1 = 1.5707964f;
        float oddCurvature2 = 1.5707964f;
        // Persistent control-rate cache (~48 kHz) for slow ms-scale envelope nonlinearities.
        int controlHold = 0;
        float cachedSmoothMag = 0.0f;
        float cachedProgramWeight = 0.35f;
        float cachedOddProgramWeight = 0.65f;
        float cachedBiasShift = 0.0f;
        float cachedSech2Bias = 1.0f;
        float cachedHotKnee = 0.0f;
        float cachedInputPeakEst = 0.0f;
        float cachedOddCurvature = 1.5707964f;
        float cachedOddFund = 0.0f;
        float cachedCompShaper = 0.0f;
        float cachedCompTriodeDrive = 0.0f;
        // Per-sample linear ramp steps across the 96 kHz control interval eliminate staircase sidebands.
        float stepOddCurvature = 0.0f;
        float stepCompShaper = 0.0f;
        float stepCompTriodeDrive = 0.0f;
        float stepOddProgramWeight = 0.0f;
        float stepProgramWeight = 0.0f;
        float stepHotKnee = 0.0f;
        bool controlSeeded = false;
        bool yinControlsDirty = false;
    };

    ChannelState state{};
    AnalogEvenStage analogEvenStage{};
    const adaa_detail::AdaaTables* adaaTables = &adaa_detail::tables();
    double sampleRate = 48000.0;
    int controlInterval = 1;
    float invControlInterval = 1.0f;
    float yinMacro = 0.0f;
    float yangMacro = 0.0f;
    float dcBlockCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
    float biasAttackCoefficient = 0.0f;
    float biasReleaseCoefficient = 0.0f;
    float biasGlideCoefficient = 0.0f;
    float oddFundCalCoefficient = 0.0f;
    // Control-rate step coefficients (exact K-sample equivalents of the per-sample constants).
    float envelopeAttackControl = 0.0f;
    float envelopeReleaseControl = 0.0f;
    float biasAttackControl = 0.0f;
    float biasReleaseControl = 0.0f;
    float biasGlideControl = 0.0f;
    float oddFundCalControl = 0.0f;
    float gridAttackControl = 0.0f;
    float gridReleaseControl = 0.0f;
    float peakPowerCoefficient1 = 0.0f;
    float peakPowerCoefficient2 = 0.0f;
    float slowPeakCoefficient = 0.0f;
    float transientPeakCoefficient = 0.0f;
    float envPowerCoefficient = 0.0f;
    float gridAttackCoefficient = 0.0f;
    float gridReleaseCoefficient = 0.0f;
    float circuitCouplingCoefficient = 0.0f;
    float circuitPlateLoadCoefficient = 0.0f;
    float circuitGridAttackCoefficient = 0.0f;
    float circuitGridReleaseCoefficient = 0.0f;
    float evenHotLowpassCoefficient = 0.0f;

    struct AdaaState {
        float lastInput = 0.0f;
        double lastAntiderivative = 0.0;
        bool antiderivativeValid = false;
    };
    struct Adaa2State {
        double x0 = 0.0;
        double x1 = 0.0;
        double f2x0 = 0.0;
        double f2x1 = 0.0;
        bool antiderivativesValid = false;
    };
    struct AdaaPair {
        Adaa2State odd;
        Adaa2State even;
        Adaa2State evenHot;
        AdaaState triode;
        AdaaState driveOdd;
        AdaaState driveEven;
        AdaaState driveCircuit;
    };
    AdaaPair adaa{};
    bool antialias = true;
    bool adaa2Enabled = true;
    static constexpr float kAdaaSafetyCutoff = 1.0e-6f;
    static constexpr float kTanhSeriesMaxSpan = 0.125f;
    static constexpr double kAdaa2ZeroSpan = 1.0e-9;
    static constexpr double kAdaa2OutputBound = 2.5;
    static constexpr float kOddRestCurvature = 1.5707964f;
    static constexpr float kGridBiasDepth = 0.30f;
    static constexpr float kTriodeSatDrive = 1.2f;
    static constexpr float kTriodeSatTrim = 0.45f;
    static constexpr float kFundCompScale = 0.95f;
    static constexpr float kFundCompCalMin = 0.35f;
    static constexpr float kFundCompCalMax = 1.0f;
    static constexpr float kAnalyticDerate = 0.80f;
    static constexpr float kOddGain = 0.82f;
    static constexpr float kHotKneeStart = 0.0224f;
    static constexpr float kHotKneeFull = 0.0891f;
    static constexpr float kInvHotKneeSpan = 1.0f / (kHotKneeFull - kHotKneeStart);
    static constexpr float kCircuitGridThreshold = 0.12f;
    static constexpr float kCircuitGridDepth = 0.24f;
#if YINYENG_ENABLE_WDF
    static constexpr float kCircuitBlend = 0.35f;
#else
    static constexpr float kCircuitBlend = 0.0f;
#endif
    static constexpr float kEvenNormalisation = 0.187f;

    float linkedEnvelopeMagnitude = -1.0f;
    float evenResidualGain = 1.0f;

    std::uint64_t driftSampleIndex = 0;
    inline void advanceDrift() noexcept { ++driftSampleIndex; }
    std::uint64_t driftOverrideIndex = 0;
    float driftOverrideValue = 1.0f;

    // Interval-averaged tanh in the drive domain, with the closed series for
    // small steps and table-backed ln cosh for larger ones.
    static inline float antialiasTanh(const adaa_detail::AdaaTables& tbl, AdaaState& adaaState, float x1) noexcept {
        const auto x0 = adaaState.lastInput;
        adaaState.lastInput = x1;
        const auto span = x1 - x0;
        if (std::abs(span) < kTanhSeriesMaxSpan) [[likely]] {
            adaaState.antiderivativeValid = false;
            return tanhIntervalMean(0.5f * (x0 + x1), span);
        }
        const auto f0 = adaaState.antiderivativeValid
            ? adaaState.lastAntiderivative
            : adaa_detail::fastLogCosh(tbl, static_cast<double>(x0));
        const auto f1 = adaa_detail::fastLogCosh(tbl, static_cast<double>(x1));
        adaaState.lastAntiderivative = f1;
        adaaState.antiderivativeValid = true;
        const auto value = (f1 - f0) / (static_cast<double>(x1) - static_cast<double>(x0));
        return static_cast<float>(value);
    }

#if YINYENG_DSP_NEON
    static inline float32x2_t antialiasTanh2(const adaa_detail::AdaaTables& tbl,
                                             AdaaState& stL, AdaaState& stR,
                                             float32x2_t x1v, bool enabled) noexcept {
        if (!enabled) [[unlikely]] {
            stL.lastInput = vget_lane_f32(x1v, 0);
            stR.lastInput = vget_lane_f32(x1v, 1);
            stL.antiderivativeValid = false;
            stR.antiderivativeValid = false;
            return fastTanh2(x1v);
        }
        const float x0Arr[2] = { stL.lastInput, stR.lastInput };
        const float32x2_t x0v = vld1_f32(x0Arr);
        const float32x2_t span = vsub_f32(x1v, x0v);
        if (vmaxv_f32(vabs_f32(span)) < kTanhSeriesMaxSpan) [[likely]] {
            stL.lastInput = vget_lane_f32(x1v, 0);
            stR.lastInput = vget_lane_f32(x1v, 1);
            stL.antiderivativeValid = false;
            stR.antiderivativeValid = false;
            return tanhIntervalMean2(vmul_n_f32(vadd_f32(x0v, x1v), 0.5f), span);
        }
        const float res[2] = {
            antialiasTanh(tbl, stL, vget_lane_f32(x1v, 0)),
            antialiasTanh(tbl, stR, vget_lane_f32(x1v, 1))
        };
        return vld1_f32(res);
    }
#endif

    static inline float skipResidual(Adaa2State& adaaState, float x) noexcept {
        adaaState.x0 = adaaState.x1;
        adaaState.x1 = x;
        adaaState.antiderivativesValid = false;
        return 0.0f;
    }

    // Cold fallback for degenerate windows, ADAA-1 mode, or out-of-bound divided differences.
    // Out-of-line so the common ADAA-2 path stays compact in L1I cache and registers.
    template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
    YINYENG_NOINLINE float antialiasResidualFallback(Adaa2State& adaaState,
                                                     double x0, double x1, double x2,
                                                     bool checkWindow,
                                                     Fallback fallback,
                                                     Residual residual,
                                                     Antiderivatives antiderivatives,
                                                     Second secondAntiderivative) const noexcept;

    template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
    inline float antialiasResidual(Adaa2State& adaaState, float x2f, Fallback fallback,
                                   Residual residual,
                                   Antiderivatives antiderivatives,
                                   Second secondAntiderivative) noexcept;

#if YINYENG_DSP_NEON
    // 2-lane float64x2_t stereo ADAA-2: performs both channels' 64-bit divided difference
    // in a single vdivq_f64 instruction whenever both channels are on the regular window.
    template <typename FallbackL, typename FallbackR, typename Residual, typename Antiderivatives, typename Second>
    static inline float32x2_t antialiasResidual2(HarmonicEngine& engL, HarmonicEngine& engR,
                                                 Adaa2State& stL, Adaa2State& stR,
                                                 float x2Lf, float x2Rf,
                                                 FallbackL fallbackL, FallbackR fallbackR,
                                                 Residual residual,
                                                 Antiderivatives antiderivatives,
                                                 Second secondAntiderivative) noexcept {
        const double x2L = static_cast<double>(x2Lf), x2R = static_cast<double>(x2Rf);
        const double x1L = stL.x1, x0L = stL.x0;
        const double x1R = stR.x1, x0R = stR.x0;
        stL.x0 = x1L; stL.x1 = x2L;
        stR.x0 = x1R; stR.x1 = x2R;

        const double stepL = x2L - x1L, innerL = x1L - x0L, spanL = x2L - x0L;
        const double stepR = x2R - x1R, innerR = x1R - x0R, spanR = x2R - x0R;

        const bool regularL = engL.adaa2Enabled && std::abs(spanL) >= kAdaa2ZeroSpan
            && std::abs(stepL) >= kAdaa2ZeroSpan && std::abs(innerL) >= kAdaa2ZeroSpan;
        const bool regularR = engR.adaa2Enabled && std::abs(spanR) >= kAdaa2ZeroSpan
            && std::abs(stepR) >= kAdaa2ZeroSpan && std::abs(innerR) >= kAdaa2ZeroSpan;

        if (regularL && regularR) [[likely]] {
            const double f2x2L = secondAntiderivative(x2L);
            const double f2x1L = stL.antiderivativesValid ? stL.f2x1 : secondAntiderivative(x1L);
            const double f2x0L = stL.antiderivativesValid ? stL.f2x0 : secondAntiderivative(x0L);
            const double f2x2R = secondAntiderivative(x2R);
            const double f2x1R = stR.antiderivativesValid ? stR.f2x1 : secondAntiderivative(x1R);
            const double f2x0R = stR.antiderivativesValid ? stR.f2x0 : secondAntiderivative(x0R);

            stL.f2x0 = f2x1L; stL.f2x1 = f2x2L; stL.antiderivativesValid = true;
            stR.f2x0 = f2x1R; stR.f2x1 = f2x2R; stR.antiderivativesValid = true;

            const double dfArr[2] = { f2x2L - f2x1L, f2x2R - f2x1R };
            const double dbArr[2] = { f2x1L - f2x0L, f2x1R - f2x0R };
            const double stArr[2] = { stepL, stepR };
            const double inArr[2] = { innerL, innerR };
            const double spArr[2] = { spanL, spanR };
            const float64x2_t dFwd = vld1q_f64(dfArr);
            const float64x2_t dBwd = vld1q_f64(dbArr);
            const float64x2_t stepV = vld1q_f64(stArr);
            const float64x2_t innerV = vld1q_f64(inArr);
            const float64x2_t spanV = vld1q_f64(spArr);
            const float64x2_t num = vmulq_n_f64(vfmsq_f64(vmulq_f64(dFwd, innerV), dBwd, stepV), 2.0);
            const float64x2_t den = vmulq_f64(vmulq_f64(stepV, innerV), spanV);
            const float64x2_t cand = vdivq_f64(num, den);

            const double cL = vgetq_lane_f64(cand, 0);
            const double cR = vgetq_lane_f64(cand, 1);
            if (std::abs(cL) <= kAdaa2OutputBound && std::abs(cR) <= kAdaa2OutputBound) [[likely]]
                return vcvt_f32_f64(cand);

            const float outL = std::abs(cL) <= kAdaa2OutputBound
                ? static_cast<float>(cL)
                : engL.antialiasResidualFallback(stL, x0L, x1L, x2L, false, fallbackL, residual,
                                                 antiderivatives, secondAntiderivative);
            const float outR = std::abs(cR) <= kAdaa2OutputBound
                ? static_cast<float>(cR)
                : engR.antialiasResidualFallback(stR, x0R, x1R, x2R, false, fallbackR, residual,
                                                 antiderivatives, secondAntiderivative);
            const float out[2] = { outL, outR };
            return vld1_f32(out);
        }

        // At least one lane hit a degenerate window: dispatch per lane.
        const auto runOne = [&](HarmonicEngine& eng, Adaa2State& st, double x0, double x1, double x2,
                                double step, double inner, double span, bool reg, auto&& fb) noexcept -> float {
            if (reg) {
                const double f2x2 = secondAntiderivative(x2);
                const double f2x1 = st.antiderivativesValid ? st.f2x1 : secondAntiderivative(x1);
                const double f2x0 = st.antiderivativesValid ? st.f2x0 : secondAntiderivative(x0);
                const double c = 2.0 * ((f2x2 - f2x1) * inner - (f2x1 - f2x0) * step) / (step * inner * span);
                st.f2x0 = f2x1; st.f2x1 = f2x2; st.antiderivativesValid = true;
                if (std::abs(c) <= kAdaa2OutputBound)
                    return static_cast<float>(c);
                return eng.antialiasResidualFallback(st, x0, x1, x2, false, fb, residual,
                                                     antiderivatives, secondAntiderivative);
            }
            return eng.antialiasResidualFallback(st, x0, x1, x2, true, fb, residual,
                                                 antiderivatives, secondAntiderivative);
        };
        const float out[2] = {
            runOne(engL, stL, x0L, x1L, x2L, stepL, innerL, spanL, regularL, fallbackL),
            runOne(engR, stR, x0R, x1R, x2R, stepR, innerR, spanR, regularR, fallbackR)
        };
        return vld1_f32(out);
    }
#endif

    static inline float tanhDriveFundamental(float u) noexcept {
        u = std::clamp(u, 0.0f, 8.0f);
        return u * (1.0f + 0.8784f * u)
                 / (1.0f + 0.6169f * u + 0.6912f * u * u);
    }

    static inline double triodeLogCoshHalf(const adaa_detail::AdaaTables& tbl, double t, double c) noexcept {
        return 0.5 * (adaa_detail::fastLogCosh(tbl, t + c) + adaa_detail::fastLogCosh(tbl, c - t));
    }

    // Updates slow stereo-linked envelope & bias controls at >=96 kHz (strictly above 2x20kHz
    // x^2 Nyquist) with linear per-sample interpolation across the interval.
    inline void refreshLinkedControls(float rectified, float drift) noexcept {
        const auto smoothMag = std::sqrt(2.0f * std::max(state.envPower2, 0.0f));
        state.cachedSmoothMag = smoothMag;
        if (smoothMag > state.envelope)
            state.envelope = smoothMag + envelopeAttackControl * (state.envelope - smoothMag);
        else
            state.envelope = smoothMag + envelopeReleaseControl * (state.envelope - smoothMag);

        constexpr float kLevelDensity = 1.5f;
        const auto scaledEnv = state.envelope * 3.0f;
        const auto densityFloor = std::min(scaledEnv, 1.0f);
        const auto densityOverdrive = std::max(scaledEnv - 1.0f, 0.0f);
        const auto densityShape = densityOverdrive > 0.0f ? std::sqrt(densityOverdrive) : 0.0f;
        const auto targetProgramWeight = 0.35f + 0.65f * (densityFloor + kLevelDensity * densityShape);

        constexpr float kOddWeightFloor = 0.65f;
        const auto oddDensityShape = densityOverdrive > 0.0f ? fastLog1p(densityOverdrive) : 0.0f;
        const auto targetOddProgramWeight = kOddWeightFloor
            + (1.0f - kOddWeightFloor) * (densityFloor + oddDensityShape);

        if (smoothMag > state.gridBias)
            state.gridBias = smoothMag + gridAttackControl * (state.gridBias - smoothMag);
        else
            state.gridBias = smoothMag + gridReleaseControl * (state.gridBias - smoothMag);

        const auto triodeBias = kGridBiasDepth * std::min(state.gridBias, 2.0f);
        const auto biasShift = kTriodeSatDrive * triodeBias;
        state.cachedBiasShift = biasShift;
        const auto tanhBias = fastTanh(biasShift);
        state.cachedSech2Bias = 1.0f - tanhBias * tanhBias;

        if (rectified > state.biasFollower)
            state.biasFollower = rectified + biasAttackControl * (state.biasFollower - rectified);
        else
            state.biasFollower = rectified + biasReleaseControl * (state.biasFollower - rectified);
        const auto targetBias = 0.6f * std::min(state.biasFollower, 1.0f);
        const auto biasTarget = targetBias * drift;
        state.yangBias = biasTarget + biasGlideControl * (state.yangBias - biasTarget);
        const auto targetHotKnee = std::clamp((state.envelope - kHotKneeStart) * kInvHotKneeSpan, 0.0f, 1.0f);

        if (!state.controlSeeded || controlInterval == 1) {
            state.cachedProgramWeight = targetProgramWeight;
            state.cachedOddProgramWeight = targetOddProgramWeight;
            state.cachedHotKnee = targetHotKnee;
            state.stepProgramWeight = 0.0f;
            state.stepOddProgramWeight = 0.0f;
            state.stepHotKnee = 0.0f;
        } else {
            state.stepProgramWeight = (targetProgramWeight - state.cachedProgramWeight) * invControlInterval;
            state.stepOddProgramWeight = (targetOddProgramWeight - state.cachedOddProgramWeight) * invControlInterval;
            state.stepHotKnee = (targetHotKnee - state.cachedHotKnee) * invControlInterval;
            state.cachedProgramWeight += state.stepProgramWeight;
            state.cachedOddProgramWeight += state.stepOddProgramWeight;
            state.cachedHotKnee += state.stepHotKnee;
        }
    }

    // Updates slow per-channel YIN compensation controls at >=96 kHz (or immediately on burst).
    inline void refreshYinControls(float oddDrive, float sech2Bias, bool useControlCoeff) noexcept {
        const auto inputPeakEst = std::sqrt(2.0f * std::max(state.inputPower2, 0.0f));
        state.cachedInputPeakEst = inputPeakEst;
        const auto compPeak = std::max(inputPeakEst, state.transientPeak);

        const auto oddEnvelope = inputPeakEst * oddDrive;
        const auto oddEnvelope2 = oddEnvelope * oddEnvelope;
        const auto targetCurvature = kOddRestCurvature * (1.0f + oddEnvelope2 / (oddEnvelope2 + 1.0f));

        const auto measuredOddFund = std::sqrt(2.0f * std::max(state.oddPowerEnv, 0.0f));
        const auto analyticOddFund = kAnalyticDerate * tanhDriveFundamental(oddDrive * inputPeakEst);
        const auto calTarget = analyticOddFund > 1.0e-5f
            ? std::clamp(measuredOddFund / analyticOddFund, kFundCompCalMin, kFundCompCalMax)
            : kFundCompCalMax;
        const auto calCoeff = useControlCoeff ? oddFundCalControl : oddFundCalCoefficient;
        state.oddFundCal = calTarget + calCoeff * (state.oddFundCal - calTarget);
        const auto oddFund = std::max(measuredOddFund, analyticOddFund * state.oddFundCal);
        state.cachedOddFund = oddFund;

        const auto compEnvelope = compPeak * oddDrive;
        const auto compEnvelope2 = compEnvelope * compEnvelope;
        const auto shaperRoot = std::sqrt(1.0f + targetCurvature * targetCurvature * compEnvelope2);
        const auto targetCompShaper = oddDrive * (shaperRoot - 1.0f) / (shaperRoot + 1.0f);

        const auto envAmp = std::min(oddFund, 1.4f);
        const auto envAmp2 = envAmp * envAmp;
        const auto compTriode = std::min(1.2f * sech2Bias / (1.0f + 0.35f * sech2Bias * envAmp2), 1.1f);
        const auto driveRatio = compPeak > 1.0e-6f ? std::min(oddFund / compPeak, 4.0f) : oddDrive;
        const auto targetCompTriodeDrive = kFundCompScale * driveRatio * compTriode;

        if (!state.controlSeeded || !useControlCoeff || controlInterval == 1) {
            state.cachedOddCurvature = targetCurvature;
            state.cachedCompShaper = targetCompShaper;
            state.cachedCompTriodeDrive = targetCompTriodeDrive;
            state.stepOddCurvature = 0.0f;
            state.stepCompShaper = 0.0f;
            state.stepCompTriodeDrive = 0.0f;
        } else {
            state.stepOddCurvature = (targetCurvature - state.cachedOddCurvature) * invControlInterval;
            state.stepCompShaper = (targetCompShaper - state.cachedCompShaper) * invControlInterval;
            state.stepCompTriodeDrive = (targetCompTriodeDrive - state.cachedCompTriodeDrive) * invControlInterval;
            state.cachedOddCurvature += state.stepOddCurvature;
            state.cachedCompShaper += state.stepCompShaper;
            state.cachedCompTriodeDrive += state.stepCompTriodeDrive;
        }
    }

    inline void stepLinkedControls() noexcept {
        state.cachedProgramWeight += state.stepProgramWeight;
        state.cachedOddProgramWeight += state.stepOddProgramWeight;
        state.cachedHotKnee += state.stepHotKnee;
    }

    inline void stepYinControls() noexcept {
        state.cachedOddCurvature += state.stepOddCurvature;
        state.cachedCompShaper += state.stepCompShaper;
        state.cachedCompTriodeDrive += state.stepCompTriodeDrive;
    }
};

template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
YINYENG_NOINLINE float HarmonicEngine::antialiasResidualFallback(
    Adaa2State& adaaState, double x0, double x1, double x2, bool checkWindow,
    Fallback fallback, Residual residual, Antiderivatives antiderivatives,
    Second secondAntiderivative) const noexcept {
    const auto step = x2 - x1;
    const auto inner = x1 - x0;
    const auto span = x2 - x0;
    const auto hasAdaa1 = std::abs(step) >= kAdaaSafetyCutoff;
    const auto adaa1 = [&] { return (antiderivatives(x2).first - antiderivatives(x1).first) / step; };

    if (!checkWindow) {
        if (hasAdaa1)
            return static_cast<float>(adaa1());
        return fallback();
    }

    if (std::abs(span) < kAdaa2ZeroSpan) {
        adaaState.antiderivativesValid = false;
        auto centroid = [residual](double point) noexcept {
            return static_cast<float>(residual(point));
        };
        float value;
        if (std::abs(inner) < kAdaa2ZeroSpan) {
            value = centroid((x0 + x1 + x2) / 3.0);
        } else {
            const auto a = x2;
            const auto b = x1;
            const auto da = a - b;
            const auto scale = std::max(1.0, std::max(std::abs(a), std::abs(b)));
            const auto middleEps = std::sqrt(std::numeric_limits<float>::epsilon()) * scale;
            value = centroid(a + (b - a) / 3.0);
            if (adaa2Enabled && std::abs(da) > middleEps) {
                const auto newest = antiderivatives(a);
                const auto quotient = 2.0 * (newest.first * da
                                           - newest.second
                                           + secondAntiderivative(b)) / (da * da);
                if (std::abs(quotient) <= kAdaa2OutputBound)
                    value = static_cast<float>(quotient);
            }
        }
        return std::isfinite(value) ? value : fallback();
    }

    if (!adaa2Enabled) {
        adaaState.antiderivativesValid = false;
        if (hasAdaa1) {
            const auto value = adaa1();
            if (std::isfinite(value))
                return static_cast<float>(value);
        }
        return fallback();
    }

    // One of the inner intervals collapsed while the outer span is non-zero.
    const auto f2x2 = secondAntiderivative(x2);
    const auto f2x1 = adaaState.antiderivativesValid
        ? adaaState.f2x1
        : secondAntiderivative(x1);
    const auto f2x0 = adaaState.antiderivativesValid
        ? adaaState.f2x0
        : secondAntiderivative(x0);
    const auto forward = std::abs(step) < kAdaa2ZeroSpan
        ? antiderivatives(0.5 * (x1 + x2)).first
        : (f2x2 - f2x1) / step;
    const auto backward = std::abs(inner) < kAdaa2ZeroSpan
        ? antiderivatives(0.5 * (x0 + x1)).first
        : (f2x1 - f2x0) / inner;
    const auto candidate = 2.0 * (forward - backward) / span;
    adaaState.f2x0 = f2x1;
    adaaState.f2x1 = f2x2;
    adaaState.antiderivativesValid = true;
    if (std::abs(candidate) <= kAdaa2OutputBound)
        return static_cast<float>(candidate);
    if (hasAdaa1)
        return static_cast<float>(adaa1());
    return fallback();
}

template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
inline float HarmonicEngine::antialiasResidual(Adaa2State& adaaState, float x2f, Fallback fallback,
                                               Residual residual,
                                               Antiderivatives antiderivatives,
                                               Second secondAntiderivative) noexcept {
    const auto x2 = static_cast<double>(x2f);
    const auto x1 = adaaState.x1;
    const auto x0 = adaaState.x0;
    adaaState.x0 = x1;
    adaaState.x1 = x2;

    const auto step = x2 - x1;
    const auto inner = x1 - x0;
    const auto span = x2 - x0;

    if (adaa2Enabled && std::abs(span) >= kAdaa2ZeroSpan
        && std::abs(step) >= kAdaa2ZeroSpan && std::abs(inner) >= kAdaa2ZeroSpan) [[likely]] {
        const auto f2x2 = secondAntiderivative(x2);
        const auto f2x1 = adaaState.antiderivativesValid
            ? adaaState.f2x1
            : secondAntiderivative(x1);
        const auto f2x0 = adaaState.antiderivativesValid
            ? adaaState.f2x0
            : secondAntiderivative(x0);
        const auto deltaForward = f2x2 - f2x1;
        const auto deltaBackward = f2x1 - f2x0;
        const auto candidate = 2.0 * (deltaForward * inner - deltaBackward * step)
                             / (step * inner * span);
        adaaState.f2x0 = f2x1;
        adaaState.f2x1 = f2x2;
        adaaState.antiderivativesValid = true;
        if (std::abs(candidate) <= kAdaa2OutputBound) [[likely]]
            return static_cast<float>(candidate);
        return antialiasResidualFallback(adaaState, x0, x1, x2, false, fallback, residual,
                                         antiderivatives, secondAntiderivative);
    }

    return antialiasResidualFallback(adaaState, x0, x1, x2, true, fallback, residual,
                                     antiderivatives, secondAntiderivative);
}

template <bool YinActive, bool YangActive>
inline float HarmonicEngine::processInline(float input, float evenInput) noexcept {
    constexpr float kMaxInput = 256.0f;
    input = std::abs(input) <= kMaxInput
        ? input
        : (std::isfinite(input) ? std::copysign(kMaxInput, input) : 0.0f);
    evenInput = std::abs(evenInput) <= kMaxInput
        ? evenInput
        : (std::isfinite(evenInput) ? std::copysign(kMaxInput, evenInput) : 0.0f);
    advanceDrift();

    const auto& tbl = *adaaTables;
    const auto rectified = linkedEnvelopeMagnitude >= 0.0f
        ? linkedEnvelopeMagnitude
        : std::abs(input);
    const auto envSq = rectified * rectified;
    state.envPower1 = envSq + envPowerCoefficient * (state.envPower1 - envSq);
    state.envPower2 = state.envPower1 + envPowerCoefficient * (state.envPower2 - state.envPower1);

    const bool doControl = --state.controlHold <= 0;
    if (doControl) {
        state.controlHold = controlInterval;
        const auto drift = driftOverrideIndex == driftSampleIndex
            ? driftOverrideValue
            : evaluateDrift(driftSampleIndex, sampleRate);
        refreshLinkedControls(rectified, drift);
    } else {
        stepLinkedControls();
    }

    constexpr float kDrivePerMacro = 1.0f;
    const auto oddDrive = 1.0f + kDrivePerMacro * yinMacro;
    const auto evenDrive = 1.0f + kDrivePerMacro * yangMacro;

    const auto driveTanh = [&tbl](float t, AdaaState& adaaState, bool enabled) noexcept {
        if (!enabled) [[unlikely]] {
            adaaState.lastInput = t;
            adaaState.antiderivativeValid = false;
            return fastTanh(t);
        }
        return antialiasTanh(tbl, adaaState, t);
    };

    float oddDelta = 0.0f;
    if constexpr (YinActive) {
        const auto inSq = input * input;
        state.inputPower1 = inSq + peakPowerCoefficient1 * (state.inputPower1 - inSq);
        state.inputPower2 = state.inputPower1 + peakPowerCoefficient2 * (state.inputPower2 - state.inputPower1);
        state.slowPower = state.inputPower2 + slowPeakCoefficient * (state.slowPower - state.inputPower2);

        // Squared comparison eliminates std::sqrt(2*slowPower) bit-identically.
        constexpr float kRiseRatioSq = 1.6f * 1.6f;
        constexpr float kBurstFloor = 1.0e-6f;
        const bool burstActive = state.inputPower2 > kRiseRatioSq * state.slowPower;
        if (burstActive) {
            state.transientPeak = std::max(std::abs(input), state.transientPeak * transientPeakCoefficient);
        } else if (state.transientPeak > 0.0f) {
            state.transientPeak *= transientPeakCoefficient;
            if (state.transientPeak <= state.cachedInputPeakEst || state.transientPeak < kBurstFloor)
                state.transientPeak = 0.0f;
        }

        const auto tOdd = input * oddDrive;
        const auto xOdd = driveTanh(tOdd, adaa.driveOdd, antialias);
        const auto xOdd2 = xOdd * xOdd;
        state.oddPowerEnv = xOdd2 + envelopeReleaseCoefficient * (state.oddPowerEnv - xOdd2);

        if (doControl || burstActive || state.yinControlsDirty) {
            refreshYinControls(oddDrive, state.cachedSech2Bias, doControl);
            state.yinControlsDirty = false;
        } else {
            stepYinControls();
        }
        if (doControl)
            state.controlSeeded = true;

        const auto oddCurvature = state.cachedOddCurvature;
        const auto uOdd = tOdd * oddCurvature;
        const auto yinOn = yinMacro > 0.0f;

        const auto curvature = static_cast<double>(oddCurvature);
        const auto oddDirect = [tOdd, curvature] { return static_cast<float>(adaa_detail::oddShape(tOdd, curvature)); };
        auto oddShaped = 0.0f;
        auto shaperBasis = input;
        if (antialias && yinOn) [[likely]] {
            const auto uDirect = [uOdd] { return static_cast<float>(adaa_detail::oddShape(uOdd, 1.0)); };
            const auto curvatureMean = adaa2Enabled
                ? (oddCurvature + state.oddCurvature1 + state.oddCurvature2) * (1.0f / 3.0f)
                : 0.5f * (oddCurvature + state.oddCurvature1);
            oddShaped = antialiasResidual(adaa.odd, uOdd, uDirect,
                                          [](double u) noexcept { return adaa_detail::oddShape(u, 1.0); },
                                          [](double u) noexcept { return adaa_detail::oddShapeAntiderivativesUnit(u); },
                                          [&tbl](double u) noexcept { return adaa_detail::fastOddShapeSecond(tbl, u); })
                      / curvatureMean;
            shaperBasis = adaa2Enabled ? (input + state.in1 + state.in2) * (1.0f / 3.0f) : 0.5f * (input + state.in1);
        } else {
            skipResidual(adaa.odd, uOdd);
            oddShaped = yinOn ? oddDirect() : 0.0f;
        }
        const auto oddResidual = oddShaped - shaperBasis * oddDrive;

        const auto biasShift = state.cachedBiasShift;
        float triodeResidual = 0.0f;
        if (antialias && yinOn) [[likely]] {
            const auto x1 = xOdd;
            const auto x0 = adaa.triode.lastInput;
            const auto step = x1 - x0;
            const auto span = kTriodeSatDrive * step;
            adaa.triode.lastInput = x1;
            if (std::abs(span) < kTanhSeriesMaxSpan) [[likely]] {
                const auto mid = kTriodeSatDrive * 0.5f * (x0 + x1);
                triodeResidual = 0.5f * (tanhIntervalMean(mid + biasShift, span)
                                         - tanhIntervalMean(biasShift - mid, span));
            } else {
                const auto k = static_cast<double>(kTriodeSatDrive);
                const auto value = (triodeLogCoshHalf(tbl, k * x1, biasShift)
                                    - triodeLogCoshHalf(tbl, k * x0, biasShift))
                                 / (k * (static_cast<double>(x1) - static_cast<double>(x0)));
                triodeResidual = static_cast<float>(value);
            }
        } else {
            adaa.triode.lastInput = xOdd;
            if (yinOn) {
                const auto triodeBias = biasShift * (1.0f / kTriodeSatDrive);
                triodeResidual = 0.5f * (fastTanh((xOdd + triodeBias) * kTriodeSatDrive)
                                         - fastTanh((triodeBias - xOdd) * kTriodeSatDrive));
            }
        }

        if (yinOn) [[likely]] {
            const auto triodeBasis = antialias
                ? 0.25f * (input + 2.0f * state.in1 + state.in2)
                : input;
            oddDelta = kOddGain * yinMacro * state.cachedOddProgramWeight
                * ((oddResidual + state.cachedCompShaper * shaperBasis)
                   + kTriodeSatTrim * (triodeResidual - state.cachedCompTriodeDrive * triodeBasis));
        }
        state.oddCurvature2 = state.oddCurvature1;
        state.oddCurvature1 = oddCurvature;
    } else {
        // YIN settled at zero: keep history continuous without evaluating YIN shapers/envelopes.
        if (doControl)
            state.controlSeeded = true;
        adaa.driveOdd.lastInput = input;
        adaa.driveOdd.antiderivativeValid = false;
        skipResidual(adaa.odd, input * kOddRestCurvature);
        adaa.triode.lastInput = 0.0f;
        state.oddCurvature2 = state.oddCurvature1;
        state.oddCurvature1 = kOddRestCurvature;
    }

    // ---- YANG branch ----
    float evenDelta = 0.0f;
    if constexpr (YangActive) {
        const auto tEven = evenInput * evenDrive;
        const auto tCircuit = evenInput * (evenDrive + state.yangBias * (2.0f / 3.0f));
        const auto yangOn = yangMacro > 0.0f;
        const auto xEven = driveTanh(tEven, adaa.driveEven, antialias);
        const auto circuitDrive = driveTanh(tCircuit, adaa.driveCircuit, antialias);
        state.circuitCoupling = circuitDrive + circuitCouplingCoefficient * (state.circuitCoupling - circuitDrive);
        const auto coupledCircuitDrive = circuitDrive - state.circuitCoupling;
        const auto gridExcursion = std::max(std::abs(coupledCircuitDrive) - kCircuitGridThreshold, 0.0f);
        if (gridExcursion > state.circuitGridCharge)
            state.circuitGridCharge = gridExcursion + circuitGridAttackCoefficient * (state.circuitGridCharge - gridExcursion);
        else
            state.circuitGridCharge = gridExcursion + circuitGridReleaseCoefficient * (state.circuitGridCharge - gridExcursion);
        const auto circuitGridGain = 1.0f - kCircuitGridDepth * std::min(state.circuitGridCharge, 1.0f);
        const auto biasedCircuitDrive = coupledCircuitDrive * circuitGridGain;
        const auto circuitEven = yangOn ? analogEvenStage.process(biasedCircuitDrive) : 0.0f;
        state.circuitPlateLoad = circuitEven + circuitPlateLoadCoefficient * (state.circuitPlateLoad - circuitEven);

        const auto xEven2 = xEven * xEven;
        const auto hotKnee = state.cachedHotKnee;
        const auto evenPoly = static_cast<float>(adaa_detail::kEvenPoly) * (1.5f * xEven2 + 0.5f * xEven2 * xEven2);
        const auto evenBaseDirect = [xEven, evenPoly] {
            return evenPoly + static_cast<float>(adaa_detail::kEvenUpper * adaa_detail::evenUpper(xEven, adaa_detail::kEvenKnee));
        };
        const auto evenHotDirect = [xEven, evenPoly] {
            return evenPoly + static_cast<float>(adaa_detail::kEvenUpper * adaa_detail::evenUpper(xEven, adaa_detail::kEvenKneeHot));
        };
        auto evenBase = 0.0f;
        auto hotResidual = 0.0f;
        if (antialias) [[likely]] {
            if (yangOn) [[likely]] {
                const auto evenResidualFn = [](double t) noexcept {
                    return adaa_detail::adaaEvenResidual(t, adaa_detail::kEvenKnee);
                };
                const auto evenAntiderivativesFn = [](double t) noexcept {
                    return adaa_detail::adaaEvenAntiderivatives(t, adaa_detail::kEvenKnee);
                };
                const auto evenHotResidualFn = [](double t) noexcept {
                    return adaa_detail::adaaEvenResidual(t, adaa_detail::kEvenKneeHot);
                };
                const auto evenHotAntiderivativesFn = [](double t) noexcept {
                    return adaa_detail::adaaEvenAntiderivatives(t, adaa_detail::kEvenKneeHot);
                };
                evenBase = hotKnee < 1.0f
                    ? antialiasResidual(adaa.even, xEven, evenBaseDirect, evenResidualFn,
                                        evenAntiderivativesFn,
                                        [&tbl](double t) noexcept { return adaa_detail::fastEvenBaseSecond(tbl, t); })
                    : skipResidual(adaa.even, xEven);
                hotResidual = hotKnee > 0.0f
                    ? antialiasResidual(adaa.evenHot, xEven, evenHotDirect, evenHotResidualFn,
                                        evenHotAntiderivativesFn,
                                        [&tbl](double t) noexcept { return adaa_detail::fastEvenHotSecond(tbl, t); })
                    : skipResidual(adaa.evenHot, xEven);
            } else {
                skipResidual(adaa.even, xEven);
                skipResidual(adaa.evenHot, xEven);
            }
        } else {
            skipResidual(adaa.even, xEven);
            skipResidual(adaa.evenHot, xEven);
            if (yangOn) {
                evenBase = evenBaseDirect();
                hotResidual = evenHotDirect();
            }
        }
        state.evenHotLowpass = hotResidual
            + evenHotLowpassCoefficient * (state.evenHotLowpass - hotResidual);
        state.evenHotLowpass2 = state.evenHotLowpass
            + evenHotLowpassCoefficient * (state.evenHotLowpass2 - state.evenHotLowpass);
        const auto evenResidual = evenBase + hotKnee * (state.evenHotLowpass2 - evenBase);
        const auto loadedCircuitEven = state.circuitPlateLoad;
        float transformerDensity = 0.0f;
        if (antialias && yangOn) [[likely]] {
            const auto x1 = loadedCircuitEven;
            const auto x0 = state.prevLoadedCircuit;
            const auto x1Sq = x1 * x1;
            const auto x0Sq = x0 * x0;
            const auto sumSq = x1Sq + x0Sq;
            const auto q2 = sumSq + x1 * x0;
            transformerDensity = q2 * (1.0f / 3.0f) - 0.1f * (sumSq * q2 - x1Sq * x0Sq);
        } else {
            const auto circuitEnergy = loadedCircuitEven * loadedCircuitEven;
            transformerDensity = circuitEnergy * (1.0f - 0.5f * circuitEnergy);
        }
        state.prevLoadedCircuit = loadedCircuitEven;
        const auto circuitResidual = yangOn ? circuitEven + 0.8f * transformerDensity : 0.0f;
        state.circuitEvenLowpass = circuitResidual
            + evenHotLowpassCoefficient * (state.circuitEvenLowpass - circuitResidual);
        state.circuitEvenLowpass2 = state.circuitEvenLowpass
            + evenHotLowpassCoefficient * (state.circuitEvenLowpass2 - state.circuitEvenLowpass);
        if (yangOn) [[likely]] {
            evenDelta = evenResidualGain * yangMacro * state.cachedProgramWeight * kEvenNormalisation
                * ((1.0f - kCircuitBlend) * evenResidual
                   + kCircuitBlend * state.circuitEvenLowpass2);
        }
    } else {
        adaa.driveEven.lastInput = evenInput;
        adaa.driveEven.antiderivativeValid = false;
        adaa.driveCircuit.lastInput = evenInput;
        adaa.driveCircuit.antiderivativeValid = false;
        skipResidual(adaa.even, evenInput);
        skipResidual(adaa.evenHot, evenInput);
        state.circuitCoupling *= circuitCouplingCoefficient;
        state.circuitGridCharge *= circuitGridReleaseCoefficient;
        state.circuitPlateLoad *= circuitPlateLoadCoefficient;
        state.prevLoadedCircuit = state.circuitPlateLoad;
        state.evenHotLowpass *= evenHotLowpassCoefficient;
        state.evenHotLowpass2 = state.evenHotLowpass
            + evenHotLowpassCoefficient * (state.evenHotLowpass2 - state.evenHotLowpass);
        state.circuitEvenLowpass *= evenHotLowpassCoefficient;
        state.circuitEvenLowpass2 = state.circuitEvenLowpass
            + evenHotLowpassCoefficient * (state.circuitEvenLowpass2 - state.circuitEvenLowpass);
    }

    // DC-block each path independently.
    if constexpr (YinActive)
        state.dcOdd = oddDelta + dcBlockCoefficient * (state.dcOdd - oddDelta);
    else
        state.dcOdd *= dcBlockCoefficient;
    if constexpr (YangActive)
        state.dcEven = evenDelta + dcBlockCoefficient * (state.dcEven - evenDelta);
    else
        state.dcEven *= dcBlockCoefficient;

    const auto blockedOdd = oddDelta - state.dcOdd;
    const auto blockedEven = evenDelta - state.dcEven;

    state.in2 = state.in1;
    state.in1 = input;

    constexpr float kResidualGain = 1.8f;
    return input + kResidualGain * (blockedOdd + blockedEven);
}

template <bool YinActive, bool YangActive>
inline void HarmonicEngine::processStereoInline(HarmonicEngine& left, HarmonicEngine& right,
                                                float inputL, float evenInputL,
                                                float inputR, float evenInputR,
                                                float& outL, float& outR) noexcept {
    constexpr float kMaxInput = 256.0f;
    const auto clampIn = [](float v) noexcept {
        return std::abs(v) <= kMaxInput
            ? v
            : (std::isfinite(v) ? std::copysign(kMaxInput, v) : 0.0f);
    };
    inputL = clampIn(inputL);
    evenInputL = clampIn(evenInputL);
    inputR = clampIn(inputR);
    evenInputR = clampIn(evenInputR);
#if !YINYENG_DSP_NEON
    const bool restoreLinked = left.linkedEnvelopeMagnitude < 0.0f;
    if (restoreLinked) {
        const float mag = std::max(std::abs(inputL), std::abs(inputR));
        left.linkedEnvelopeMagnitude = mag;
        right.linkedEnvelopeMagnitude = mag;
    }
    outL = left.processInline<YinActive, YangActive>(inputL, evenInputL);
    outR = right.processInline<YinActive, YangActive>(inputR, evenInputR);
    if (restoreLinked) {
        left.linkedEnvelopeMagnitude = -1.0f;
        right.linkedEnvelopeMagnitude = -1.0f;
    }
#else
    left.advanceDrift();
    right.advanceDrift();

    const auto& tbl = *left.adaaTables;
    const auto rectified = left.linkedEnvelopeMagnitude >= 0.0f
        ? left.linkedEnvelopeMagnitude
        : std::max(std::abs(inputL), std::abs(inputR));
    const auto envSq = rectified * rectified;
    left.state.envPower1 = envSq + left.envPowerCoefficient * (left.state.envPower1 - envSq);
    left.state.envPower2 = left.state.envPower1 + left.envPowerCoefficient * (left.state.envPower2 - left.state.envPower1);

    const bool doControl = --left.state.controlHold <= 0;
    if (doControl) {
        left.state.controlHold = left.controlInterval;
        const auto drift = left.driftOverrideIndex == left.driftSampleIndex
            ? left.driftOverrideValue
            : evaluateDrift(left.driftSampleIndex, left.sampleRate);
        left.refreshLinkedControls(rectified, drift);
    } else {
        left.stepLinkedControls();
    }

    const auto yinMacro = left.yinMacro;
    const auto yangMacro = left.yangMacro;
    const auto oddDrive = 1.0f + yinMacro;
    const auto evenDrive = 1.0f + yangMacro;
    const bool aa = left.antialias;
    const bool adaa2 = left.adaa2Enabled;

    const float inArr[2] = { inputL, inputR };
    const float evArr[2] = { evenInputL, evenInputR };
    const float32x2_t inV = vld1_f32(inArr);
    const float32x2_t evV = vld1_f32(evArr);

    float32x2_t oddDeltaV = vdup_n_f32(0.0f);
    if constexpr (YinActive) {
        const float32x2_t inSqV = vmul_f32(inV, inV);
        const float p1Arr[2] = { left.state.inputPower1, right.state.inputPower1 };
        const float p2Arr[2] = { left.state.inputPower2, right.state.inputPower2 };
        const float spArr[2] = { left.state.slowPower, right.state.slowPower };
        const float32x2_t p1V = vfma_n_f32(inSqV, vsub_f32(vld1_f32(p1Arr), inSqV), left.peakPowerCoefficient1);
        const float32x2_t p2V = vfma_n_f32(p1V, vsub_f32(vld1_f32(p2Arr), p1V), left.peakPowerCoefficient2);
        const float32x2_t spV = vfma_n_f32(p2V, vsub_f32(vld1_f32(spArr), p2V), left.slowPeakCoefficient);
        left.state.inputPower1 = vget_lane_f32(p1V, 0);
        right.state.inputPower1 = vget_lane_f32(p1V, 1);
        left.state.inputPower2 = vget_lane_f32(p2V, 0);
        right.state.inputPower2 = vget_lane_f32(p2V, 1);
        left.state.slowPower = vget_lane_f32(spV, 0);
        right.state.slowPower = vget_lane_f32(spV, 1);

        constexpr float kRiseRatioSq = 1.6f * 1.6f;
        constexpr float kBurstFloor = 1.0e-6f;
        const bool burstL = left.state.inputPower2 > kRiseRatioSq * left.state.slowPower;
        const bool burstR = right.state.inputPower2 > kRiseRatioSq * right.state.slowPower;
        if (burstL)
            left.state.transientPeak = std::max(std::abs(inputL), left.state.transientPeak * left.transientPeakCoefficient);
        else if (left.state.transientPeak > 0.0f) {
            left.state.transientPeak *= left.transientPeakCoefficient;
            if (left.state.transientPeak <= left.state.cachedInputPeakEst || left.state.transientPeak < kBurstFloor)
                left.state.transientPeak = 0.0f;
        }
        if (burstR)
            right.state.transientPeak = std::max(std::abs(inputR), right.state.transientPeak * right.transientPeakCoefficient);
        else if (right.state.transientPeak > 0.0f) {
            right.state.transientPeak *= right.transientPeakCoefficient;
            if (right.state.transientPeak <= right.state.cachedInputPeakEst || right.state.transientPeak < kBurstFloor)
                right.state.transientPeak = 0.0f;
        }

        const float32x2_t tOddV = vmul_n_f32(inV, oddDrive);
        const float32x2_t xOddV = antialiasTanh2(tbl, left.adaa.driveOdd, right.adaa.driveOdd, tOddV, aa);
        const float32x2_t xOddSqV = vmul_f32(xOddV, xOddV);
        const float oeArr[2] = { left.state.oddPowerEnv, right.state.oddPowerEnv };
        const float32x2_t oeV = vfma_n_f32(xOddSqV, vsub_f32(vld1_f32(oeArr), xOddSqV), left.envelopeReleaseCoefficient);
        left.state.oddPowerEnv = vget_lane_f32(oeV, 0);
        right.state.oddPowerEnv = vget_lane_f32(oeV, 1);

        if (doControl || burstL || left.state.yinControlsDirty) {
            left.refreshYinControls(oddDrive, left.state.cachedSech2Bias, doControl);
            left.state.yinControlsDirty = false;
        } else {
            left.stepYinControls();
        }
        if (doControl || burstR || right.state.yinControlsDirty) {
            right.refreshYinControls(oddDrive, left.state.cachedSech2Bias, doControl);
            right.state.yinControlsDirty = false;
        } else {
            right.stepYinControls();
        }
        if (doControl) {
            left.state.controlSeeded = true;
            right.state.controlSeeded = true;
        }

        const float curvL = left.state.cachedOddCurvature;
        const float curvR = right.state.cachedOddCurvature;
        const float curvArr[2] = { curvL, curvR };
        const float32x2_t uOddV = vmul_f32(tOddV, vld1_f32(curvArr));
        const float uOddL = vget_lane_f32(uOddV, 0);
        const float uOddR = vget_lane_f32(uOddV, 1);
        const bool yinOn = yinMacro > 0.0f;

        float32x2_t oddShapedV = vdup_n_f32(0.0f);
        float32x2_t shaperBasisV = inV;
        if (aa && yinOn) [[likely]] {
            const float curvMeanArr[2] = {
                adaa2 ? (curvL + left.state.oddCurvature1 + left.state.oddCurvature2) * (1.0f / 3.0f)
                      : 0.5f * (curvL + left.state.oddCurvature1),
                adaa2 ? (curvR + right.state.oddCurvature1 + right.state.oddCurvature2) * (1.0f / 3.0f)
                      : 0.5f * (curvR + right.state.oddCurvature1)
            };
            const auto oddUnitV = antialiasResidual2(
                left, right, left.adaa.odd, right.adaa.odd, uOddL, uOddR,
                [uOddL] { return static_cast<float>(adaa_detail::oddShape(uOddL, 1.0)); },
                [uOddR] { return static_cast<float>(adaa_detail::oddShape(uOddR, 1.0)); },
                [](double u) noexcept { return adaa_detail::oddShape(u, 1.0); },
                [](double u) noexcept { return adaa_detail::oddShapeAntiderivativesUnit(u); },
                [&tbl](double u) noexcept { return adaa_detail::fastOddShapeSecond(tbl, u); });
            oddShapedV = vdiv_f32(oddUnitV, vld1_f32(curvMeanArr));
            const float basisArr[2] = {
                adaa2 ? (inputL + left.state.in1 + left.state.in2) * (1.0f / 3.0f) : 0.5f * (inputL + left.state.in1),
                adaa2 ? (inputR + right.state.in1 + right.state.in2) * (1.0f / 3.0f) : 0.5f * (inputR + right.state.in1)
            };
            shaperBasisV = vld1_f32(basisArr);
        } else {
            skipResidual(left.adaa.odd, uOddL);
            skipResidual(right.adaa.odd, uOddR);
            if (yinOn) {
                const float d[2] = {
                    static_cast<float>(adaa_detail::oddShape(vget_lane_f32(tOddV, 0), static_cast<double>(curvL))),
                    static_cast<float>(adaa_detail::oddShape(vget_lane_f32(tOddV, 1), static_cast<double>(curvR)))
                };
                oddShapedV = vld1_f32(d);
            }
        }
        const float32x2_t oddResidualV = vfms_n_f32(oddShapedV, shaperBasisV, oddDrive);

        const float biasShift = left.state.cachedBiasShift;
        float32x2_t triodeResidualV = vdup_n_f32(0.0f);
        if (aa && yinOn) [[likely]] {
            const float x1L = vget_lane_f32(xOddV, 0), x1R = vget_lane_f32(xOddV, 1);
            const float x0L = left.adaa.triode.lastInput, x0R = right.adaa.triode.lastInput;
            left.adaa.triode.lastInput = x1L;
            right.adaa.triode.lastInput = x1R;
            const float spanL = kTriodeSatDrive * (x1L - x0L);
            const float spanR = kTriodeSatDrive * (x1R - x0R);
            if (std::abs(spanL) < kTanhSeriesMaxSpan && std::abs(spanR) < kTanhSeriesMaxSpan) [[likely]] {
                const float midL = kTriodeSatDrive * 0.5f * (x0L + x1L);
                const float midR = kTriodeSatDrive * 0.5f * (x0R + x1R);
                const float mids[4] = { midL + biasShift, biasShift - midL, midR + biasShift, biasShift - midR };
                const float spans[4] = { spanL, spanL, spanR, spanR };
                const float32x4_t tm = tanhIntervalMean4(vld1q_f32(mids), vld1q_f32(spans));
                const float tr[2] = {
                    0.5f * (vgetq_lane_f32(tm, 0) - vgetq_lane_f32(tm, 1)),
                    0.5f * (vgetq_lane_f32(tm, 2) - vgetq_lane_f32(tm, 3))
                };
                triodeResidualV = vld1_f32(tr);
            } else {
                const auto evalTriode = [&](float x0, float x1, float span) noexcept -> float {
                    if (std::abs(span) < kTanhSeriesMaxSpan) {
                        const float mid = kTriodeSatDrive * 0.5f * (x0 + x1);
                        return 0.5f * (tanhIntervalMean(mid + biasShift, span)
                                       - tanhIntervalMean(biasShift - mid, span));
                    }
                    const double k = static_cast<double>(kTriodeSatDrive);
                    return static_cast<float>(
                        (triodeLogCoshHalf(tbl, k * x1, biasShift) - triodeLogCoshHalf(tbl, k * x0, biasShift))
                        / (k * (static_cast<double>(x1) - static_cast<double>(x0))));
                };
                const float tr[2] = { evalTriode(x0L, x1L, spanL), evalTriode(x0R, x1R, spanR) };
                triodeResidualV = vld1_f32(tr);
            }
        } else {
            left.adaa.triode.lastInput = vget_lane_f32(xOddV, 0);
            right.adaa.triode.lastInput = vget_lane_f32(xOddV, 1);
            if (yinOn) {
                const float mL = vget_lane_f32(xOddV, 0) * kTriodeSatDrive;
                const float mR = vget_lane_f32(xOddV, 1) * kTriodeSatDrive;
                const float args[4] = { mL + biasShift, biasShift - mL, mR + biasShift, biasShift - mR };
                const float32x4_t tv = fastTanh4(vld1q_f32(args));
                const float tr[2] = {
                    0.5f * (vgetq_lane_f32(tv, 0) - vgetq_lane_f32(tv, 1)),
                    0.5f * (vgetq_lane_f32(tv, 2) - vgetq_lane_f32(tv, 3))
                };
                triodeResidualV = vld1_f32(tr);
            }
        }

        if (yinOn) [[likely]] {
            const float triodeBasisArr[2] = {
                aa ? 0.25f * (inputL + 2.0f * left.state.in1 + left.state.in2) : inputL,
                aa ? 0.25f * (inputR + 2.0f * right.state.in1 + right.state.in2) : inputR
            };
            const float compShaperArr[2] = { left.state.cachedCompShaper, right.state.cachedCompShaper };
            const float compTriodeArr[2] = { left.state.cachedCompTriodeDrive, right.state.cachedCompTriodeDrive };
            const float32x2_t oddPart = vfma_f32(oddResidualV, vld1_f32(compShaperArr), shaperBasisV);
            const float32x2_t triodePart = vfms_f32(triodeResidualV, vld1_f32(compTriodeArr), vld1_f32(triodeBasisArr));
            oddDeltaV = vmul_n_f32(vfma_n_f32(oddPart, triodePart, kTriodeSatTrim),
                                   kOddGain * yinMacro * left.state.cachedOddProgramWeight);
        }
        left.state.oddCurvature2 = left.state.oddCurvature1;
        left.state.oddCurvature1 = curvL;
        right.state.oddCurvature2 = right.state.oddCurvature1;
        right.state.oddCurvature1 = curvR;
    } else {
        if (doControl) {
            left.state.controlSeeded = true;
            right.state.controlSeeded = true;
        }
        left.adaa.driveOdd.lastInput = inputL; left.adaa.driveOdd.antiderivativeValid = false;
        right.adaa.driveOdd.lastInput = inputR; right.adaa.driveOdd.antiderivativeValid = false;
        skipResidual(left.adaa.odd, inputL * kOddRestCurvature);
        skipResidual(right.adaa.odd, inputR * kOddRestCurvature);
        left.adaa.triode.lastInput = 0.0f;
        right.adaa.triode.lastInput = 0.0f;
        left.state.oddCurvature2 = left.state.oddCurvature1; left.state.oddCurvature1 = kOddRestCurvature;
        right.state.oddCurvature2 = right.state.oddCurvature1; right.state.oddCurvature1 = kOddRestCurvature;
    }

    float32x2_t evenDeltaV = vdup_n_f32(0.0f);
    if constexpr (YangActive) {
        const bool yangOn = yangMacro > 0.0f;
        const float32x2_t tEvenV = vmul_n_f32(evV, evenDrive);
        const float32x2_t tCircuitV = vmul_n_f32(evV, evenDrive + left.state.yangBias * (2.0f / 3.0f));
        const float32x2_t xEvenV = antialiasTanh2(tbl, left.adaa.driveEven, right.adaa.driveEven, tEvenV, aa);
        const float32x2_t circuitDriveV = antialiasTanh2(tbl, left.adaa.driveCircuit, right.adaa.driveCircuit, tCircuitV, aa);

        const float ccArr[2] = { left.state.circuitCoupling, right.state.circuitCoupling };
        const float32x2_t ccV = vfma_n_f32(circuitDriveV, vsub_f32(vld1_f32(ccArr), circuitDriveV),
                                           left.circuitCouplingCoefficient);
        left.state.circuitCoupling = vget_lane_f32(ccV, 0);
        right.state.circuitCoupling = vget_lane_f32(ccV, 1);

        const float32x2_t coupledV = vsub_f32(circuitDriveV, ccV);
        const float32x2_t excV = vmax_f32(vsub_f32(vabs_f32(coupledV), vdup_n_f32(kCircuitGridThreshold)), vdup_n_f32(0.0f));
        const float gcArr[2] = { left.state.circuitGridCharge, right.state.circuitGridCharge };
        const float32x2_t gcOld = vld1_f32(gcArr);
        const uint32x2_t gcAtkMask = vcgt_f32(excV, gcOld);
        const float32x2_t gcCoeff = vbsl_f32(gcAtkMask, vdup_n_f32(left.circuitGridAttackCoefficient),
                                             vdup_n_f32(left.circuitGridReleaseCoefficient));
        const float32x2_t gcV = vfma_f32(excV, vsub_f32(gcOld, excV), gcCoeff);
        left.state.circuitGridCharge = vget_lane_f32(gcV, 0);
        right.state.circuitGridCharge = vget_lane_f32(gcV, 1);

        const float32x2_t gridGainV = vfms_n_f32(vdup_n_f32(1.0f), vmin_f32(gcV, vdup_n_f32(1.0f)), kCircuitGridDepth);
        const float32x2_t biasedV = vmul_f32(coupledV, gridGainV);
        float circEvenL = 0.0f, circEvenR = 0.0f;
        if (yangOn) [[likely]] {
            AnalogEvenStage::processStereo(left.analogEvenStage, right.analogEvenStage,
                                           vget_lane_f32(biasedV, 0), vget_lane_f32(biasedV, 1),
                                           circEvenL, circEvenR);
        }
        const float circEvenArr[2] = { circEvenL, circEvenR };
        const float32x2_t circEvenV = vld1_f32(circEvenArr);
        const float plArr[2] = { left.state.circuitPlateLoad, right.state.circuitPlateLoad };
        const float32x2_t plV = vfma_n_f32(circEvenV, vsub_f32(vld1_f32(plArr), circEvenV),
                                           left.circuitPlateLoadCoefficient);
        left.state.circuitPlateLoad = vget_lane_f32(plV, 0);
        right.state.circuitPlateLoad = vget_lane_f32(plV, 1);

        const float xEvenL = vget_lane_f32(xEvenV, 0), xEvenR = vget_lane_f32(xEvenV, 1);
        const float hotKnee = left.state.cachedHotKnee;
        const auto evenDirect = [](float x, double knee) noexcept {
            const float x2 = x * x;
            const float poly = static_cast<float>(adaa_detail::kEvenPoly) * (1.5f * x2 + 0.5f * x2 * x2);
            return poly + static_cast<float>(adaa_detail::kEvenUpper * adaa_detail::evenUpper(x, knee));
        };
        float32x2_t evenBaseV = vdup_n_f32(0.0f);
        float32x2_t hotResidualV = vdup_n_f32(0.0f);
        if (aa) [[likely]] {
            if (yangOn) [[likely]] {
                if (hotKnee < 1.0f) {
                    evenBaseV = antialiasResidual2(
                        left, right, left.adaa.even, right.adaa.even, xEvenL, xEvenR,
                        [xEvenL, &evenDirect] { return evenDirect(xEvenL, adaa_detail::kEvenKnee); },
                        [xEvenR, &evenDirect] { return evenDirect(xEvenR, adaa_detail::kEvenKnee); },
                        [](double t) noexcept { return adaa_detail::adaaEvenResidual(t, adaa_detail::kEvenKnee); },
                        [](double t) noexcept { return adaa_detail::adaaEvenAntiderivatives(t, adaa_detail::kEvenKnee); },
                        [&tbl](double t) noexcept { return adaa_detail::fastEvenBaseSecond(tbl, t); });
                } else {
                    skipResidual(left.adaa.even, xEvenL);
                    skipResidual(right.adaa.even, xEvenR);
                }
                if (hotKnee > 0.0f) {
                    hotResidualV = antialiasResidual2(
                        left, right, left.adaa.evenHot, right.adaa.evenHot, xEvenL, xEvenR,
                        [xEvenL, &evenDirect] { return evenDirect(xEvenL, adaa_detail::kEvenKneeHot); },
                        [xEvenR, &evenDirect] { return evenDirect(xEvenR, adaa_detail::kEvenKneeHot); },
                        [](double t) noexcept { return adaa_detail::adaaEvenResidual(t, adaa_detail::kEvenKneeHot); },
                        [](double t) noexcept { return adaa_detail::adaaEvenAntiderivatives(t, adaa_detail::kEvenKneeHot); },
                        [&tbl](double t) noexcept { return adaa_detail::fastEvenHotSecond(tbl, t); });
                } else {
                    skipResidual(left.adaa.evenHot, xEvenL);
                    skipResidual(right.adaa.evenHot, xEvenR);
                }
            } else {
                skipResidual(left.adaa.even, xEvenL); skipResidual(right.adaa.even, xEvenR);
                skipResidual(left.adaa.evenHot, xEvenL); skipResidual(right.adaa.evenHot, xEvenR);
            }
        } else {
            skipResidual(left.adaa.even, xEvenL); skipResidual(right.adaa.even, xEvenR);
            skipResidual(left.adaa.evenHot, xEvenL); skipResidual(right.adaa.evenHot, xEvenR);
            if (yangOn) {
                const float eb[2] = { evenDirect(xEvenL, adaa_detail::kEvenKnee), evenDirect(xEvenR, adaa_detail::kEvenKnee) };
                const float eh[2] = { evenDirect(xEvenL, adaa_detail::kEvenKneeHot), evenDirect(xEvenR, adaa_detail::kEvenKneeHot) };
                evenBaseV = vld1_f32(eb);
                hotResidualV = vld1_f32(eh);
            }
        }

        const float eh1Arr[2] = { left.state.evenHotLowpass, right.state.evenHotLowpass };
        const float eh2Arr[2] = { left.state.evenHotLowpass2, right.state.evenHotLowpass2 };
        const float32x2_t eh1V = vfma_n_f32(hotResidualV, vsub_f32(vld1_f32(eh1Arr), hotResidualV),
                                            left.evenHotLowpassCoefficient);
        const float32x2_t eh2V = vfma_n_f32(eh1V, vsub_f32(vld1_f32(eh2Arr), eh1V),
                                            left.evenHotLowpassCoefficient);
        left.state.evenHotLowpass = vget_lane_f32(eh1V, 0);
        right.state.evenHotLowpass = vget_lane_f32(eh1V, 1);
        left.state.evenHotLowpass2 = vget_lane_f32(eh2V, 0);
        right.state.evenHotLowpass2 = vget_lane_f32(eh2V, 1);
        const float32x2_t evenResidualV = vfma_n_f32(evenBaseV, vsub_f32(eh2V, evenBaseV), hotKnee);

        const float prevPlArr[2] = { left.state.prevLoadedCircuit, right.state.prevLoadedCircuit };
        const float32x2_t x0V = vld1_f32(prevPlArr);
        float32x2_t tdV;
        if (aa && yangOn) [[likely]] {
            const float32x2_t x1Sq = vmul_f32(plV, plV);
            const float32x2_t x0Sq = vmul_f32(x0V, x0V);
            const float32x2_t sumSq = vadd_f32(x1Sq, x0Sq);
            const float32x2_t q2 = vfma_f32(sumSq, plV, x0V);
            tdV = vfms_n_f32(vmul_n_f32(q2, 1.0f / 3.0f),
                             vfms_f32(vmul_f32(sumSq, q2), x1Sq, x0Sq), 0.1f);
        } else {
            const float32x2_t ce = vmul_f32(plV, plV);
            tdV = vmul_f32(ce, vfms_n_f32(vdup_n_f32(1.0f), ce, 0.5f));
        }
        left.state.prevLoadedCircuit = vget_lane_f32(plV, 0);
        right.state.prevLoadedCircuit = vget_lane_f32(plV, 1);

        const float32x2_t circResV = yangOn ? vfma_n_f32(circEvenV, tdV, 0.8f) : vdup_n_f32(0.0f);
        const float ce1Arr[2] = { left.state.circuitEvenLowpass, right.state.circuitEvenLowpass };
        const float ce2Arr[2] = { left.state.circuitEvenLowpass2, right.state.circuitEvenLowpass2 };
        const float32x2_t ce1V = vfma_n_f32(circResV, vsub_f32(vld1_f32(ce1Arr), circResV),
                                            left.evenHotLowpassCoefficient);
        const float32x2_t ce2V = vfma_n_f32(ce1V, vsub_f32(vld1_f32(ce2Arr), ce1V),
                                            left.evenHotLowpassCoefficient);
        left.state.circuitEvenLowpass = vget_lane_f32(ce1V, 0);
        right.state.circuitEvenLowpass = vget_lane_f32(ce1V, 1);
        left.state.circuitEvenLowpass2 = vget_lane_f32(ce2V, 0);
        right.state.circuitEvenLowpass2 = vget_lane_f32(ce2V, 1);

        if (yangOn) [[likely]] {
            const float32x2_t blended = vfma_n_f32(vmul_n_f32(evenResidualV, 1.0f - kCircuitBlend),
                                                   ce2V, kCircuitBlend);
            evenDeltaV = vmul_n_f32(blended, left.evenResidualGain * yangMacro
                                             * left.state.cachedProgramWeight * kEvenNormalisation);
        }
    } else {
        left.adaa.driveEven.lastInput = evenInputL; left.adaa.driveEven.antiderivativeValid = false;
        right.adaa.driveEven.lastInput = evenInputR; right.adaa.driveEven.antiderivativeValid = false;
        left.adaa.driveCircuit.lastInput = evenInputL; left.adaa.driveCircuit.antiderivativeValid = false;
        right.adaa.driveCircuit.lastInput = evenInputR; right.adaa.driveCircuit.antiderivativeValid = false;
        skipResidual(left.adaa.even, evenInputL); skipResidual(right.adaa.even, evenInputR);
        skipResidual(left.adaa.evenHot, evenInputL); skipResidual(right.adaa.evenHot, evenInputR);
        left.state.circuitCoupling *= left.circuitCouplingCoefficient;
        right.state.circuitCoupling *= right.circuitCouplingCoefficient;
        left.state.circuitGridCharge *= left.circuitGridReleaseCoefficient;
        right.state.circuitGridCharge *= right.circuitGridReleaseCoefficient;
        left.state.circuitPlateLoad *= left.circuitPlateLoadCoefficient;
        right.state.circuitPlateLoad *= right.circuitPlateLoadCoefficient;
        left.state.prevLoadedCircuit = left.state.circuitPlateLoad;
        right.state.prevLoadedCircuit = right.state.circuitPlateLoad;
        const float eh1Arr[2] = { left.state.evenHotLowpass, right.state.evenHotLowpass };
        const float eh2Arr[2] = { left.state.evenHotLowpass2, right.state.evenHotLowpass2 };
        const float ce1Arr[2] = { left.state.circuitEvenLowpass, right.state.circuitEvenLowpass };
        const float ce2Arr[2] = { left.state.circuitEvenLowpass2, right.state.circuitEvenLowpass2 };
        const float c = left.evenHotLowpassCoefficient;
        const float32x2_t eh1V = vmul_n_f32(vld1_f32(eh1Arr), c);
        const float32x2_t eh2V = vfma_n_f32(eh1V, vsub_f32(vld1_f32(eh2Arr), eh1V), c);
        const float32x2_t ce1V = vmul_n_f32(vld1_f32(ce1Arr), c);
        const float32x2_t ce2V = vfma_n_f32(ce1V, vsub_f32(vld1_f32(ce2Arr), ce1V), c);
        left.state.evenHotLowpass = vget_lane_f32(eh1V, 0); right.state.evenHotLowpass = vget_lane_f32(eh1V, 1);
        left.state.evenHotLowpass2 = vget_lane_f32(eh2V, 0); right.state.evenHotLowpass2 = vget_lane_f32(eh2V, 1);
        left.state.circuitEvenLowpass = vget_lane_f32(ce1V, 0); right.state.circuitEvenLowpass = vget_lane_f32(ce1V, 1);
        left.state.circuitEvenLowpass2 = vget_lane_f32(ce2V, 0); right.state.circuitEvenLowpass2 = vget_lane_f32(ce2V, 1);
    }

    const float dcOddArr[2] = { left.state.dcOdd, right.state.dcOdd };
    const float dcEvenArr[2] = { left.state.dcEven, right.state.dcEven };
    float32x2_t dcOddV;
    if constexpr (YinActive)
        dcOddV = vfma_n_f32(oddDeltaV, vsub_f32(vld1_f32(dcOddArr), oddDeltaV), left.dcBlockCoefficient);
    else
        dcOddV = vmul_n_f32(vld1_f32(dcOddArr), left.dcBlockCoefficient);
    float32x2_t dcEvenV;
    if constexpr (YangActive)
        dcEvenV = vfma_n_f32(evenDeltaV, vsub_f32(vld1_f32(dcEvenArr), evenDeltaV), left.dcBlockCoefficient);
    else
        dcEvenV = vmul_n_f32(vld1_f32(dcEvenArr), left.dcBlockCoefficient);
    left.state.dcOdd = vget_lane_f32(dcOddV, 0); right.state.dcOdd = vget_lane_f32(dcOddV, 1);
    left.state.dcEven = vget_lane_f32(dcEvenV, 0); right.state.dcEven = vget_lane_f32(dcEvenV, 1);

    const float32x2_t blockedSum = vadd_f32(vsub_f32(oddDeltaV, dcOddV), vsub_f32(evenDeltaV, dcEvenV));
    left.state.in2 = left.state.in1; left.state.in1 = inputL;
    right.state.in2 = right.state.in1; right.state.in1 = inputR;

    constexpr float kResidualGain = 1.8f;
    const float32x2_t outV = vfma_n_f32(inV, blockedSum, kResidualGain);
    outL = vget_lane_f32(outV, 0);
    outR = vget_lane_f32(outV, 1);
#endif
}

} // namespace yinyeng
