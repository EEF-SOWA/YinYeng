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
        yinMacro = std::clamp(yin, 0.0f, 1.0f);
        yangMacro = std::clamp(yang, 0.0f, 1.0f);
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

    // Hot-path inlined entry point for Processor::processStereo. Specialising on
    // YinActive / YangActive eliminates dead branch work when a macro is settled at zero.
    template <bool YinActive, bool YangActive>
    inline float processInline(float input, float evenInput) noexcept;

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
    };

    ChannelState state{};
    AnalogEvenStage analogEvenStage{};
    double sampleRate = 48000.0;
    float yinMacro = 0.0f;
    float yangMacro = 0.0f;
    float dcBlockCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
    float biasAttackCoefficient = 0.0f;
    float biasReleaseCoefficient = 0.0f;
    float biasGlideCoefficient = 0.0f;
    float oddFundCalCoefficient = 0.0f;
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

    float linkedEnvelopeMagnitude = -1.0f;
    float evenResidualGain = 1.0f;

    std::uint64_t driftSampleIndex = 0;
    inline void advanceDrift() noexcept { ++driftSampleIndex; }
    std::uint64_t driftOverrideIndex = 0;
    float driftOverrideValue = 1.0f;

    // Interval-averaged tanh in the drive domain, with the closed series for
    // small steps and table-backed ln cosh for larger ones.
    static inline float antialiasTanh(AdaaState& adaaState, float x1) noexcept {
        const auto x0 = adaaState.lastInput;
        adaaState.lastInput = x1;
        const auto span = x1 - x0;
        if (std::abs(span) < kTanhSeriesMaxSpan) {
            adaaState.antiderivativeValid = false;
            return tanhIntervalMean(0.5f * (x0 + x1), span);
        }
        const auto f0 = adaaState.antiderivativeValid
            ? adaaState.lastAntiderivative
            : adaa_detail::fastLogCosh(static_cast<double>(x0));
        const auto f1 = adaa_detail::fastLogCosh(static_cast<double>(x1));
        adaaState.lastAntiderivative = f1;
        adaaState.antiderivativeValid = true;
        const auto value = (f1 - f0) / (static_cast<double>(x1) - static_cast<double>(x0));
        return static_cast<float>(value);
    }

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

    static inline float tanhDriveFundamental(float u) noexcept {
        u = std::clamp(u, 0.0f, 8.0f);
        return u * (1.0f + 0.8784f * u)
                 / (1.0f + 0.6169f * u + 0.6912f * u * u);
    }

    static inline double triodeLogCoshHalf(double t, double c) noexcept {
        return 0.5 * (adaa_detail::fastLogCosh(t + c) + adaa_detail::fastLogCosh(c - t));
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

    const auto rectified = linkedEnvelopeMagnitude >= 0.0f
        ? linkedEnvelopeMagnitude
        : std::abs(input);
    // Cascaded 2-pole x^2 RMS estimator keeps rectified ripple out of programWeight and triodeBias.
    const auto envSq = rectified * rectified;
    state.envPower1 = envSq + envPowerCoefficient * (state.envPower1 - envSq);
    state.envPower2 = state.envPower1 + envPowerCoefficient * (state.envPower2 - state.envPower1);
    const auto smoothMag = std::sqrt(2.0f * std::max(state.envPower2, 0.0f));
    if (smoothMag > state.envelope)
        state.envelope = smoothMag + envelopeAttackCoefficient * (state.envelope - smoothMag);
    else
        state.envelope = smoothMag + envelopeReleaseCoefficient * (state.envelope - smoothMag);

    constexpr float kDrivePerMacro = 1.0f;
    const auto oddDrive = 1.0f + kDrivePerMacro * yinMacro;
    const auto evenDrive = 1.0f + kDrivePerMacro * yangMacro;

    constexpr float kLevelDensity = 1.5f;
    const auto scaledEnv = state.envelope * 3.0f;
    const auto densityFloor = std::min(scaledEnv, 1.0f);
    const auto densityOverdrive = std::max(scaledEnv - 1.0f, 0.0f);
    const auto densityShape = densityOverdrive > 0.0f ? std::sqrt(densityOverdrive) : 0.0f;
    const auto programWeight = 0.35f + 0.65f * (densityFloor + kLevelDensity * densityShape);

    const auto driveTanh = [](float t, AdaaState& adaaState, bool enabled) noexcept {
        if (!enabled) [[unlikely]] {
            adaaState.lastInput = t;
            adaaState.antiderivativeValid = false;
            return fastTanh(t);
        }
        return antialiasTanh(adaaState, t);
    };

    constexpr float kOddRestCurvature = 1.5707964f;
    constexpr float kGridBiasDepth = 0.30f;
    constexpr float kTriodeSatDrive = 1.2f;
    constexpr float kTriodeSatTrim = 0.45f;
    constexpr float kFundCompScale = 0.95f;
    constexpr float kFundCompCalMin = 0.35f;
    constexpr float kFundCompCalMax = 1.0f;
    constexpr float kAnalyticDerate = 0.80f;
    constexpr float kOddGain = 0.82f;

    // Bandlimited 2-pole x^2 RMS peak estimator avoids |x| harmonic beat aliasing.
    const auto inSq = input * input;
    state.inputPower1 = inSq + peakPowerCoefficient1 * (state.inputPower1 - inSq);
    state.inputPower2 = state.inputPower1 + peakPowerCoefficient2 * (state.inputPower2 - state.inputPower1);
    const auto inputPeakEst = std::sqrt(2.0f * std::max(state.inputPower2, 0.0f));

    state.slowPower = state.inputPower2 + slowPeakCoefficient * (state.slowPower - state.inputPower2);
    const auto slowPeak = std::sqrt(2.0f * std::max(state.slowPower, 0.0f));

    // A sudden burst or processor attack ramp outruns the 2-pole RMS estimator.
    // While the estimate rises well above its slow follower, hold the real peak
    // so compensation stays in phase; it decays back to exactly zero once settled.
    constexpr float kRiseRatio = 1.6f;
    constexpr float kBurstFloor = 1.0e-6f;
    const auto absInput = std::abs(input);
    if (inputPeakEst > kRiseRatio * slowPeak) {
        state.transientPeak = std::max(absInput, state.transientPeak * transientPeakCoefficient);
    } else if (state.transientPeak > 0.0f) {
        state.transientPeak *= transientPeakCoefficient;
        if (state.transientPeak <= inputPeakEst || state.transientPeak < kBurstFloor)
            state.transientPeak = 0.0f;
    }
    const auto compPeak = std::max(inputPeakEst, state.transientPeak);

    const auto oddEnvelope = inputPeakEst * oddDrive;
    const auto oddEnvelope2 = oddEnvelope * oddEnvelope;
    const auto oddCurvature = kOddRestCurvature * (1.0f + oddEnvelope2 / (oddEnvelope2 + 1.0f));
    const auto tOdd = input * oddDrive;
    const auto uOdd = tOdd * oddCurvature;

    if (smoothMag > state.gridBias)
        state.gridBias = smoothMag + gridAttackCoefficient * (state.gridBias - smoothMag);
    else
        state.gridBias = smoothMag + gridReleaseCoefficient * (state.gridBias - smoothMag);

    // Drive ADAA history and the power/calibration followers track every sample,
    // including while a macro is at zero, so turning it up starts continuous.
    const auto yinOn = yinMacro > 0.0f;
    const auto xOdd = driveTanh(tOdd, adaa.driveOdd, antialias);
    const auto xOdd2 = xOdd * xOdd;
    state.oddPowerEnv = xOdd2 + envelopeReleaseCoefficient * (state.oddPowerEnv - xOdd2);
    const auto measuredOddFund = std::sqrt(2.0f * std::max(state.oddPowerEnv, 0.0f));
    const auto analyticOddFund = kAnalyticDerate
        * tanhDriveFundamental(oddDrive * inputPeakEst);
    const auto calTarget = analyticOddFund > 1.0e-5f
        ? std::clamp(measuredOddFund / analyticOddFund, kFundCompCalMin, kFundCompCalMax)
        : kFundCompCalMax;
    state.oddFundCal = calTarget + oddFundCalCoefficient * (state.oddFundCal - calTarget);
    const auto oddFund = std::max(measuredOddFund, analyticOddFund * state.oddFundCal);

    float oddDelta = 0.0f;
    if constexpr (YinActive) {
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
                                          [](double u) noexcept { return adaa_detail::fastOddShapeSecond(u); })
                      / curvatureMean;
            shaperBasis = adaa2Enabled ? (input + state.in1 + state.in2) * (1.0f / 3.0f) : 0.5f * (input + state.in1);
        } else {
            skipResidual(adaa.odd, uOdd);
            oddShaped = yinOn ? oddDirect() : 0.0f;
        }
        const auto oddResidual = oddShaped - shaperBasis * oddDrive;

        const auto triodeBias = kGridBiasDepth * std::min(state.gridBias, 2.0f);
        const auto triodeIn = xOdd;
        const auto biasShift = kTriodeSatDrive * triodeBias;
        float triodeResidual = 0.0f;
        if (antialias && yinOn) [[likely]] {
            const auto x1 = triodeIn;
            const auto x0 = adaa.triode.lastInput;
            const auto step = x1 - x0;
            const auto span = kTriodeSatDrive * step;
            adaa.triode.lastInput = x1;
            if (std::abs(span) < kTanhSeriesMaxSpan) {
                const auto mid = kTriodeSatDrive * 0.5f * (x0 + x1);
                triodeResidual = 0.5f * (tanhIntervalMean(mid + biasShift, span)
                                         - tanhIntervalMean(biasShift - mid, span));
            } else {
                const auto k = static_cast<double>(kTriodeSatDrive);
                const auto value = (triodeLogCoshHalf(k * x1, biasShift)
                                    - triodeLogCoshHalf(k * x0, biasShift))
                                 / (k * (static_cast<double>(x1) - static_cast<double>(x0)));
                triodeResidual = static_cast<float>(value);
            }
        } else {
            adaa.triode.lastInput = triodeIn;
            if (yinOn)
                triodeResidual = 0.5f * (fastTanh((triodeIn + triodeBias) * kTriodeSatDrive)
                                         - fastTanh((triodeBias - triodeIn) * kTriodeSatDrive));
        }

        if (yinOn) [[likely]] {
            const auto envAmp = std::min(oddFund, 1.4f);
            const auto envAmp2 = envAmp * envAmp;
            const auto compEnvelope = compPeak * oddDrive;
            const auto compEnvelope2 = compEnvelope * compEnvelope;
            const auto shaperRoot = std::sqrt(1.0f + oddCurvature * oddCurvature * compEnvelope2);
            const auto compShaper = oddDrive * (shaperRoot - 1.0f) / (shaperRoot + 1.0f);
            const auto tanhBias = fastTanh(biasShift);
            const auto sech2Bias = 1.0f - tanhBias * tanhBias;
            const auto compTriode = std::min(
                1.2f * sech2Bias / (1.0f + 0.35f * sech2Bias * envAmp2), 1.1f);
            const auto driveRatio = compPeak > 1.0e-6f
                ? std::min(oddFund / compPeak, 4.0f)
                : oddDrive;
            const auto triodeBasis = antialias
                ? 0.25f * (input + 2.0f * state.in1 + state.in2)
                : input;
            // C1-continuous at scaledEnv = 1: higher floor preserves physical A^3 low-level odd scaling (55 Hz H3)
            // while logarithmic overdrive prevents residual wavefolding into softCeiling at +24 dB.
            constexpr float kOddWeightFloor = 0.65f;
            const auto oddDensityShape = densityOverdrive > 0.0f ? std::log1p(densityOverdrive) : 0.0f;
            const auto oddProgramWeight = kOddWeightFloor
                + (1.0f - kOddWeightFloor) * (densityFloor + oddDensityShape);
            oddDelta = kOddGain * yinMacro * oddProgramWeight
                * ((oddResidual + compShaper * shaperBasis)
                   + kTriodeSatTrim * (triodeResidual - kFundCompScale * driveRatio * compTriode * triodeBasis));
        }
    } else {
        // Yin is settled at zero: keep history continuous without evaluating nonlinear shapers.
        skipResidual(adaa.odd, uOdd);
        adaa.triode.lastInput = xOdd;
    }
    state.oddCurvature2 = state.oddCurvature1;
    state.oddCurvature1 = oddCurvature;

    // ---- YANG branch ----
    constexpr float kHotKneeStart = 0.0224f;
    constexpr float kHotKneeFull = 0.0891f;
    constexpr float kInvHotKneeSpan = 1.0f / (kHotKneeFull - kHotKneeStart);
    constexpr float kCircuitGridThreshold = 0.12f;
    constexpr float kCircuitGridDepth = 0.24f;
#if YINYENG_ENABLE_WDF
    constexpr float kCircuitBlend = 0.35f;
#else
    constexpr float kCircuitBlend = 0.0f;
#endif
    constexpr float kEvenNormalisation = 0.187f;

    if (rectified > state.biasFollower)
        state.biasFollower = rectified + biasAttackCoefficient * (state.biasFollower - rectified);
    else
        state.biasFollower = rectified + biasReleaseCoefficient * (state.biasFollower - rectified);
    const auto targetBias = 0.6f * std::min(state.biasFollower, 1.0f);
    const auto drift = driftOverrideIndex == driftSampleIndex
        ? driftOverrideValue
        : evaluateDrift(driftSampleIndex, sampleRate);
    const auto biasTarget = targetBias * drift;
    state.yangBias = biasTarget + biasGlideCoefficient * (state.yangBias - biasTarget);

    const auto tEven = evenInput * evenDrive;
    const auto tCircuit = evenInput * (evenDrive + state.yangBias * (2.0f / 3.0f));
    const auto yangOn = yangMacro > 0.0f;
    // Drive/tanh ADAA history and the circuit followers stay warm while YANG
    // is at zero so turning it up starts from the same state as before.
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
    const auto circuitEven = (YangActive && yangOn) ? analogEvenStage.process(biasedCircuitDrive) : 0.0f;
    state.circuitPlateLoad = circuitEven + circuitPlateLoadCoefficient * (state.circuitPlateLoad - circuitEven);

    float evenDelta = 0.0f;
    if constexpr (YangActive) {
        const auto xEven2 = xEven * xEven;
        const auto hotKnee = std::clamp((state.envelope - kHotKneeStart) * kInvHotKneeSpan, 0.0f, 1.0f);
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
                                        evenAntiderivativesFn, adaa_detail::fastEvenBaseSecond)
                    : skipResidual(adaa.even, xEven);
                hotResidual = hotKnee > 0.0f
                    ? antialiasResidual(adaa.evenHot, xEven, evenHotDirect, evenHotResidualFn,
                                        evenHotAntiderivativesFn, adaa_detail::fastEvenHotSecond)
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
        // Tilt the hot-knee and WDF circuit residuals so the upper even series
        // rolls off instead of shelving out to H22; the smoother base knee stays
        // untouched. Two poles keep H2-H6 nearly intact while steepening the tail.
        state.evenHotLowpass = hotResidual
            + evenHotLowpassCoefficient * (state.evenHotLowpass - hotResidual);
        state.evenHotLowpass2 = state.evenHotLowpass
            + evenHotLowpassCoefficient * (state.evenHotLowpass2 - state.evenHotLowpass);
        const auto evenResidual = evenBase + hotKnee * (state.evenHotLowpass2 - evenBase);
        const auto loadedCircuitEven = state.circuitPlateLoad;
        const auto circuitEnergy = loadedCircuitEven * loadedCircuitEven;
        const auto transformerDensity = circuitEnergy * (1.0f - 0.5f * circuitEnergy);
        const auto circuitResidual = yangOn ? circuitEven + 0.8f * transformerDensity : 0.0f;
        state.circuitEvenLowpass = circuitResidual
            + evenHotLowpassCoefficient * (state.circuitEvenLowpass - circuitResidual);
        state.circuitEvenLowpass2 = state.circuitEvenLowpass
            + evenHotLowpassCoefficient * (state.circuitEvenLowpass2 - state.circuitEvenLowpass);
        if (yangOn) [[likely]] {
            evenDelta = evenResidualGain * yangMacro * programWeight * kEvenNormalisation
                * ((1.0f - kCircuitBlend) * evenResidual
                   + kCircuitBlend * state.circuitEvenLowpass2);
        }
    } else {
        skipResidual(adaa.even, xEven);
        skipResidual(adaa.evenHot, xEven);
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

} // namespace yinyeng
