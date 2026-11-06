#pragma once

namespace yinyeng {

// LevelMatcher performs bounded, program-dependent gain compensation so
// enabling harmonic saturation does not simply sound "louder" due to added
// energy. It compares dry vs. wet perceptual energy over a slow analysis
// window and only ever applies a smoothed, [-12, +12] dB correction.
class LevelMatcher {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // Feed one dry/wet sample pair per call (already summed across
    // channels or per-channel, caller's choice, as long as it is
    // consistent).
    void observe(float dry, float wet) noexcept;

    // Feed already-combined dry/wet channel powers. This preserves stereo
    // energy regardless of inter-channel phase.
    void observeEnergy(double drySquared, double wetSquared) noexcept;

    // Returns the gain to apply to the wet path this sample. When enabled is
    // false the gain smoothly relaxes toward unity rather than snapping.
    float processGain(bool enabled) noexcept;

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
