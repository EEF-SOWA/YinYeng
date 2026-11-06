#include "DSP/LevelMatcher.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// 400 ms perceptual-energy analysis window, per the plan; slower than the
// harmonic engine's own envelopes so Auto Gain reacts to overall loudness
// rather than individual transients.
constexpr float kAnalysisTimeMs = 400.0f;

// Slower gain smoother than the analysis window itself so the correction
// glides rather than pumps; still converges within a few seconds.
constexpr float kGainTimeMs = 500.0f;

constexpr float kMinGain = 0.25f; // -12 dB
constexpr float kMaxGain = 4.0f;  // +12 dB
// The energies move over 400 ms, so the sqrt and divide need not run every oversampled
// sample. Holding longer lags the gain during level changes: 0.33 ms moved output by -74 dBFS.
constexpr double kTargetHoldSeconds = 40.0e-6;
constexpr float kSilenceEnergyThreshold = 1.0e-7f;

float onePoleCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001;
    return static_cast<float>(std::exp(-1.0 / (sampleRate * timeSeconds)));
}
}

void LevelMatcher::prepare(double newSampleRate) noexcept {
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    analysisCoefficient = onePoleCoefficient(sampleRate, kAnalysisTimeMs);
    gainCoefficient = onePoleCoefficient(sampleRate, kGainTimeMs);
    targetHoldSamples = std::max(1, static_cast<int>(std::lround(sampleRate * kTargetHoldSeconds)));
    reset();
}

void LevelMatcher::reset() noexcept {
    dryEnergy = 1.0e-9;
    wetEnergy = 1.0e-9;
    gain = 1.0;
    heldTarget = 1.0f;
    targetHold = 0;
}

void LevelMatcher::observe(float dry, float wet) noexcept {
    if (!std::isfinite(dry) || !std::isfinite(wet))
        return;

    const auto drySample = static_cast<double>(dry);
    const auto wetSample = static_cast<double>(wet);
    observeEnergy(drySample * drySample, wetSample * wetSample);
}

void LevelMatcher::observeEnergy(double drySquared, double wetSquared) noexcept {
    if (!std::isfinite(drySquared) || !std::isfinite(wetSquared)
        || drySquared < 0.0 || wetSquared < 0.0)
        return;

    dryEnergy = analysisCoefficient * dryEnergy + (1.0f - analysisCoefficient) * drySquared;
    wetEnergy = analysisCoefficient * wetEnergy + (1.0f - analysisCoefficient) * wetSquared;
}

float LevelMatcher::processGain(bool enabled) noexcept {
    if (--targetHold <= 0) {
        targetHold = targetHoldSamples;
        heldTarget = 1.0f;
        if (enabled) {
            const auto isSilent = dryEnergy < kSilenceEnergyThreshold && wetEnergy < kSilenceEnergyThreshold;
            if (!isSilent) {
                const auto ratio = dryEnergy / std::max(wetEnergy, 1.0e-12);
                const auto rawTarget = std::sqrt(std::max(ratio, 0.0));
                heldTarget = std::isfinite(rawTarget)
                               ? static_cast<float>(std::clamp(rawTarget,
                                                               static_cast<double>(kMinGain),
                                                               static_cast<double>(kMaxGain)))
                               : 1.0f;
            }
        }
    }

    gain = gainCoefficient * gain + (1.0f - gainCoefficient) * heldTarget;
    if (!std::isfinite(gain))
        gain = 1.0;
    gain = std::clamp(gain, static_cast<double>(kMinGain), static_cast<double>(kMaxGain));
    return static_cast<float>(gain);
}

float LevelMatcher::compensationDb() const noexcept {
    return 20.0f * std::log10(std::max(currentGain(), 1.0e-6f));
}

} // namespace yinyeng
