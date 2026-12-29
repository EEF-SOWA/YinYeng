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
// The peak follower's release sawtooths between peaks; 0.8 ms cuts 2f0 alias
// ripple ~7 dB over 0.3 ms while preserving the 55 Hz bass H3 floor.
constexpr float kPeakSmoothMs = 0.8f;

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
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    // Force load-time ADAA table initialization off the audio thread.
    (void) adaa_detail::tables();

    dcBlockCoefficient = onePoleCoefficient(sampleRate, kDcBlockTimeMs);
    dcBlockOneMinus = 1.0f - dcBlockCoefficient;
    envelopeAttackCoefficient = onePoleCoefficient(sampleRate, kEnvelopeAttackMs);
    envelopeAttackOneMinus = 1.0f - envelopeAttackCoefficient;
    envelopeReleaseCoefficient = onePoleCoefficient(sampleRate, kEnvelopeReleaseMs);
    envelopeReleaseOneMinus = 1.0f - envelopeReleaseCoefficient;
    biasAttackCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerAttackMs);
    biasAttackOneMinus = 1.0f - biasAttackCoefficient;
    biasReleaseCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerReleaseMs);
    biasReleaseOneMinus = 1.0f - biasReleaseCoefficient;
    biasGlideCoefficient = onePoleCoefficient(sampleRate, kBiasGlideMs);
    biasGlideOneMinus = 1.0f - biasGlideCoefficient;
    oddFundCalCoefficient = onePoleCoefficient(sampleRate, kFundCompCalMs);
    oddFundCalOneMinus = 1.0f - oddFundCalCoefficient;
    peakSmoothCoefficient = onePoleCoefficient(sampleRate, kPeakSmoothMs);
    peakSmoothOneMinus = 1.0f - peakSmoothCoefficient;
    gridAttackCoefficient = onePoleCoefficient(sampleRate, kGridBiasAttackMs);
    gridAttackOneMinus = 1.0f - gridAttackCoefficient;
    gridReleaseCoefficient = onePoleCoefficient(sampleRate, kGridBiasReleaseMs);
    gridReleaseOneMinus = 1.0f - gridReleaseCoefficient;
    circuitCouplingCoefficient = onePoleCutoffCoefficient(sampleRate, kCircuitCouplingCutoffHz);
    circuitCouplingOneMinus = 1.0f - circuitCouplingCoefficient;
    circuitPlateLoadCoefficient = onePoleCutoffCoefficient(sampleRate, kCircuitPlateLoadCutoffHz);
    circuitPlateLoadOneMinus = 1.0f - circuitPlateLoadCoefficient;
    circuitGridAttackCoefficient = onePoleCoefficient(sampleRate, kCircuitGridAttackMs);
    circuitGridAttackOneMinus = 1.0f - circuitGridAttackCoefficient;
    circuitGridReleaseCoefficient = onePoleCoefficient(sampleRate, kCircuitGridReleaseMs);
    circuitGridReleaseOneMinus = 1.0f - circuitGridReleaseCoefficient;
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
