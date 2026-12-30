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

// The energies move over 400 ms, so the sqrt and divide need not run every oversampled
// sample. Holding longer lags the gain during level changes: 0.33 ms moved output by -74 dBFS.
constexpr double kTargetHoldSeconds = 40.0e-6;

float onePoleCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001;
    return static_cast<float>(std::exp(-1.0 / (sampleRate * timeSeconds)));
}
}

void LevelMatcher::prepare(double newSampleRate) noexcept {
    const auto safeSampleRate = std::isfinite(newSampleRate) && newSampleRate > 0.0 ? newSampleRate : 48000.0;
    analysisCoefficient = onePoleCoefficient(safeSampleRate, kAnalysisTimeMs);
    gainCoefficient = onePoleCoefficient(safeSampleRate, kGainTimeMs);
    targetHoldSamples = std::max(1, static_cast<int>(std::lround(safeSampleRate * kTargetHoldSeconds)));
    reset();
}

void LevelMatcher::reset() noexcept {
    dryEnergy = 1.0e-9;
    wetEnergy = 1.0e-9;
    gain = 1.0;
    heldTarget = 1.0f;
    targetHold = 0;
}

void LevelMatcher::observeEnergy(double drySquared, double wetSquared) noexcept {
    observeEnergyInline(drySquared, wetSquared);
}

float LevelMatcher::processGain(bool enabled) noexcept {
    return processGainInline(enabled);
}

float LevelMatcher::compensationDb() const noexcept {
    return 20.0f * std::log10(std::max(currentGain(), 1.0e-6f));
}

} // namespace yinyeng
