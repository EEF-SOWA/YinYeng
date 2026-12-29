#pragma once

#include <algorithm>
#include <cmath>

namespace yinyeng {

// LevelMatcher performs bounded, program-dependent gain compensation so
// enabling harmonic saturation does not simply sound "louder" due to added
// energy. It compares dry vs. wet perceptual energy over a slow analysis
// window and only ever applies a smoothed, [-12, +12] dB correction.
class LevelMatcher {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // Feed already-combined dry/wet channel powers. This preserves stereo
    // energy regardless of inter-channel phase.
    void observeEnergy(double drySquared, double wetSquared) noexcept;
    inline void observeEnergyInline(double drySquared, double wetSquared) noexcept {
        if (!std::isfinite(drySquared) || !std::isfinite(wetSquared)
            || drySquared < 0.0 || wetSquared < 0.0)
            return;

        dryEnergy = analysisCoefficient * dryEnergy + (1.0f - analysisCoefficient) * drySquared;
        wetEnergy = analysisCoefficient * wetEnergy + (1.0f - analysisCoefficient) * wetSquared;
    }

    // Returns the gain to apply to the wet path this sample. When enabled is
    // false the gain smoothly relaxes toward unity rather than snapping.
    float processGain(bool enabled) noexcept;
    inline float processGainInline(bool enabled) noexcept {
        constexpr float kMinGain = 0.25f;
        constexpr float kMaxGain = 4.0f;
        constexpr float kSilenceEnergyThreshold = 1.0e-7f;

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

    float currentGain() const noexcept { return static_cast<float>(gain); }
    void copyStateFrom(const LevelMatcher& other) noexcept {
        dryEnergy = other.dryEnergy;
        wetEnergy = other.wetEnergy;
        gain = other.gain;
        heldTarget = other.heldTarget;
        targetHold = other.targetHold;
    }
    float compensationDb() const noexcept;

private:
    // Double precision keeps every finite float sample square representable;
    // float energy accumulators can overflow on inputs above sqrt(FLT_MAX).
    double dryEnergy = 1.0e-9;
    double wetEnergy = 1.0e-9;
    // Double because at high oversampled rates the per-sample step rounds away in float, short of the target.
    double gain = 1.0;
    float heldTarget = 1.0f;
    int targetHold = 0;
    int targetHoldSamples = 1;
    float analysisCoefficient = 0.0f;
    float gainCoefficient = 0.0f;
    double sampleRate = 48000.0;
};

} // namespace yinyeng
