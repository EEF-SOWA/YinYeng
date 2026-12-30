#include "DSP/HarmonicEngine.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// Match the original 0.9995 pole at 48 kHz while preserving the same time
// response at every supported sample rate.
constexpr float kDcBlockTimeMs = 41.66f;
constexpr float kEnvelopeAttackMs = 2.0f;
constexpr float kEnvelopeReleaseMs = 80.0f;
constexpr float kBiasFollowerAttackMs = 20.0f;
constexpr float kBiasFollowerReleaseMs = 180.0f;
constexpr float kBiasGlideMs = 25.0f;
constexpr float kGridBiasAttackMs = 1.5f;
constexpr float kGridBiasReleaseMs = 140.0f;
constexpr float kCircuitCouplingCutoffHz = 12.0f;
constexpr float kCircuitPlateLoadCutoffHz = 16000.0f;
constexpr float kCircuitGridAttackMs = 1.5f;
constexpr float kCircuitGridReleaseMs = 140.0f;
constexpr float kFundCompCalMs = 150.0f;
// Cascaded x^2 RMS time constants eliminate |x| beat aliasing while keeping fast tracking.
constexpr float kPeakPower1Ms = 3.0f;
constexpr float kPeakPower2Ms = 8.0f;
constexpr float kEnvPowerMs = 2.5f;
constexpr float kSlowPeakMs = 40.0f;
constexpr float kTransientPeakReleaseMs = 25.0f;
// Upper even series tilt: two-pole lowpass on the hot-knee and circuit residuals.
constexpr float kEvenHotLowpassHz = 6000.0f;

// Thermal drift periods (seconds): incommensurate and deterministic.
constexpr double kDriftOnePeriodSeconds = 7.3;
constexpr double kDriftTwoPeriodSeconds = 19.1;
constexpr float kDriftOneDepth = 0.035f;
constexpr float kDriftTwoDepth = 0.02f;

float onePoleCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return std::exp(-1.0f / (static_cast<float>(sampleRate) * timeSeconds));
}

float onePoleCutoffCoefficient(double sampleRate, float cutoffHz) noexcept {
    const auto safeCutoff = std::max(cutoffHz, 0.001f);
    return std::exp(-2.0f * static_cast<float>(M_PI) * safeCutoff
                    / static_cast<float>(sampleRate));
}
} // namespace

void HarmonicEngine::prepare(double newSampleRate) noexcept {
    sampleRate = std::isfinite(newSampleRate) && newSampleRate > 0.0 ? newSampleRate : 48000.0;
    // Force load-time ADAA table initialization off the audio thread and cache pointer.
    adaaTables = &adaa_detail::tables();
    // Control-rate cadence: 1 interval at <= 96 kHz (44.1 kHz hosts run 88.2 kHz),
    // 2 at 176.4/192 kHz, 4 at 352.8/384 kHz. Each stays above 2x20kHz x^2 Nyquist.
    controlInterval = std::max(1, static_cast<int>(std::lround(sampleRate / 96000.0)));
    invControlInterval = 1.0f / static_cast<float>(controlInterval);
    const double controlRate = sampleRate / static_cast<double>(controlInterval);

    dcBlockCoefficient = onePoleCoefficient(sampleRate, kDcBlockTimeMs);
    envelopeAttackCoefficient = onePoleCoefficient(sampleRate, kEnvelopeAttackMs);
    envelopeReleaseCoefficient = onePoleCoefficient(sampleRate, kEnvelopeReleaseMs);
    biasAttackCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerAttackMs);
    biasReleaseCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerReleaseMs);
    biasGlideCoefficient = onePoleCoefficient(sampleRate, kBiasGlideMs);
    oddFundCalCoefficient = onePoleCoefficient(sampleRate, kFundCompCalMs);
    envelopeAttackControl = onePoleCoefficient(controlRate, kEnvelopeAttackMs);
    envelopeReleaseControl = onePoleCoefficient(controlRate, kEnvelopeReleaseMs);
    biasAttackControl = onePoleCoefficient(controlRate, kBiasFollowerAttackMs);
    biasReleaseControl = onePoleCoefficient(controlRate, kBiasFollowerReleaseMs);
    biasGlideControl = onePoleCoefficient(controlRate, kBiasGlideMs);
    oddFundCalControl = onePoleCoefficient(controlRate, kFundCompCalMs);
    gridAttackControl = onePoleCoefficient(controlRate, kGridBiasAttackMs);
    gridReleaseControl = onePoleCoefficient(controlRate, kGridBiasReleaseMs);
    peakPowerCoefficient1 = onePoleCoefficient(sampleRate, kPeakPower1Ms);
    peakPowerCoefficient2 = onePoleCoefficient(sampleRate, kPeakPower2Ms);
    slowPeakCoefficient = onePoleCoefficient(sampleRate, kSlowPeakMs);
    transientPeakCoefficient = onePoleCoefficient(sampleRate, kTransientPeakReleaseMs);
    envPowerCoefficient = onePoleCoefficient(sampleRate, kEnvPowerMs);
    gridAttackCoefficient = onePoleCoefficient(sampleRate, kGridBiasAttackMs);
    gridReleaseCoefficient = onePoleCoefficient(sampleRate, kGridBiasReleaseMs);
    circuitCouplingCoefficient = onePoleCutoffCoefficient(sampleRate, kCircuitCouplingCutoffHz);
    circuitPlateLoadCoefficient = onePoleCutoffCoefficient(sampleRate, kCircuitPlateLoadCutoffHz);
    circuitGridAttackCoefficient = onePoleCoefficient(sampleRate, kCircuitGridAttackMs);
    circuitGridReleaseCoefficient = onePoleCoefficient(sampleRate, kCircuitGridReleaseMs);
    evenHotLowpassCoefficient = onePoleCutoffCoefficient(sampleRate, kEvenHotLowpassHz);
    analogEvenStage.prepare(sampleRate);
    reset();
}

void HarmonicEngine::reset() noexcept {
    state = ChannelState{};
    analogEvenStage.reset();
    adaa = AdaaPair{};
    driftSampleIndex = 0;
    driftOverrideIndex = 0;
    driftOverrideValue = 1.0f;
    linkedEnvelopeMagnitude = -1.0f;
    evenResidualGain = 1.0f;
}

void HarmonicEngine::setComponentTolerance(float factor) noexcept {
    analogEvenStage.setComponentTolerance(factor);
}

void HarmonicEngine::setAntialiasing(bool enable) noexcept {
    antialias = enable;
}

void HarmonicEngine::setAdaa2Enabled(bool enable) noexcept {
    adaa2Enabled = enable;
}

float HarmonicEngine::evaluateDrift(std::uint64_t index, double processingSampleRate) noexcept {
    const auto rate = std::isfinite(processingSampleRate) && processingSampleRate > 0.0
        ? processingSampleRate
        : 48000.0;
    const auto seconds = static_cast<double>(index) / rate;
    return 1.0f
        + kDriftOneDepth * static_cast<float>(
            std::sin(2.0 * M_PI * seconds / kDriftOnePeriodSeconds))
        + kDriftTwoDepth * static_cast<float>(
            std::sin(2.0 * M_PI * seconds / kDriftTwoPeriodSeconds));
}

float HarmonicEngine::process(float input, float evenInput) noexcept {
    if (yinMacro > 0.0f && yangMacro > 0.0f)
        return processInline<true, true>(input, evenInput);
    if (yinMacro > 0.0f)
        return processInline<true, false>(input, evenInput);
    if (yangMacro > 0.0f)
        return processInline<false, true>(input, evenInput);
    return processInline<false, false>(input, evenInput);
}

} // namespace yinyeng
