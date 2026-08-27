#include "DSP/YinYengDSP.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace yinyeng {

namespace {
float multiplyFinite(float value, float gain) noexcept {
    const auto maximum = std::numeric_limits<float>::max();
    if (value == 0.0f || gain == 0.0f)
        return 0.0f;

    if (std::abs(value) > maximum / std::abs(gain))
        return std::signbit(value) == std::signbit(gain) ? maximum : -maximum;

    return value * gain;
}

// Fixed low-frequency extraction and fast/slow envelopes used to keep the
// harmonic path from over-exciting the low end and to attenuate harmonic
// generation during transient attacks so drum/pluck impacts stay intact.
constexpr float kLowpassCutoffHz = 200.0f;
constexpr float kLowBandGain = 0.72f;
constexpr float kAttackTimeMs = 3.0f;
constexpr float kReleaseTimeMs = 60.0f;
constexpr float kAttackAttenuation = 0.30f;

float onePoleLowpassCoefficient(double sampleRate, float cutoffHz) noexcept {
    const auto omega = 2.0 * M_PI * static_cast<double>(cutoffHz) / sampleRate;
    return static_cast<float>(std::exp(-omega));
}

float envelopeCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return static_cast<float>(std::exp(-1.0 / (sampleRate * timeSeconds)));
}
}

void Processor::prepare(double newSampleRate, std::size_t) {
    sampleRate = newSampleRate > 0.0 && std::isfinite(newSampleRate) ? newSampleRate : 48000.0;
    for (auto& engine : harmonicEngines)
        engine.prepare(sampleRate);
    levelMatcher.prepare(sampleRate);
    reset();
}

void Processor::reset() {
    for (auto& engine : harmonicEngines)
        engine.reset();
    for (auto& state : shapingStates)
        state = ShapingState{};
    levelMatcher.reset();
}

void Processor::setParameters(const Parameters& newParameters) {
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };

    parameters = newParameters;
    parameters.yin = std::clamp(finiteOr(parameters.yin, 0.0f), 0.0f, 1.0f);
    parameters.yang = std::clamp(finiteOr(parameters.yang, 0.0f), 0.0f, 1.0f);
    parameters.inputDb = std::clamp(finiteOr(parameters.inputDb, 0.0f), -24.0f, 24.0f);
    parameters.mix = std::clamp(finiteOr(parameters.mix, 1.0f), 0.0f, 1.0f);
    parameters.outputDb = std::clamp(finiteOr(parameters.outputDb, 0.0f), -24.0f, 24.0f);

    for (auto& engine : harmonicEngines)
        engine.setMacros(parameters.yin, parameters.yang);
}

float Processor::dbToGain(float db) noexcept {
    return std::pow(10.0f, db / 20.0f);
}

Processor::ShapedSample Processor::shapeChannel(float input, int channel) noexcept {
    const auto dry = multiplyFinite(input, dbToGain(parameters.inputDb));
    float wet = dry;
    if (std::isfinite(dry) && !(parameters.yin == 0.0f && parameters.yang == 0.0f)) {
        auto& shaping = shapingStates[static_cast<std::size_t>(channel)];

        const auto lowpassCoefficient = onePoleLowpassCoefficient(sampleRate, kLowpassCutoffHz);
        shaping.lowpass = lowpassCoefficient * shaping.lowpass + (1.0f - lowpassCoefficient) * dry;
        if (!std::isfinite(shaping.lowpass))
            shaping.lowpass = 0.0f;
        const auto presenceInput = dry - shaping.lowpass * kLowBandGain;

        const auto rectified = std::abs(dry);
        const auto attackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs);
        const auto releaseCoefficient = envelopeCoefficient(sampleRate, kReleaseTimeMs);
        shaping.fastEnvelope = rectified > shaping.fastEnvelope
            ? attackCoefficient * shaping.fastEnvelope + (1.0f - attackCoefficient) * rectified
            : releaseCoefficient * shaping.fastEnvelope + (1.0f - releaseCoefficient) * rectified;
        const auto slowAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs * 8.0f);
        shaping.slowEnvelope = rectified > shaping.slowEnvelope
            ? slowAttackCoefficient * shaping.slowEnvelope + (1.0f - slowAttackCoefficient) * rectified
            : releaseCoefficient * shaping.slowEnvelope + (1.0f - releaseCoefficient) * rectified;
        if (!std::isfinite(shaping.fastEnvelope))
            shaping.fastEnvelope = 0.0f;
        if (!std::isfinite(shaping.slowEnvelope))
            shaping.slowEnvelope = 0.0f;
        const auto attack = std::isfinite(presenceInput)
            ? std::max(0.0f, shaping.fastEnvelope - shaping.slowEnvelope)
            : 0.0f;

        const auto safePresenceInput = std::isfinite(presenceInput) ? presenceInput : dry;
        const auto shapedInput = safePresenceInput * (1.0f - kAttackAttenuation * attack);
        const auto shapedWet = harmonicEngines[static_cast<std::size_t>(channel)].process(shapedInput, channel);
        const auto residual = shapedWet - shapedInput;
        wet = std::isfinite(residual) ? dry + residual : dry;
    }
    return ShapedSample{ dry, wet };
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr || parameters.bypass)
        return;

    const auto mono = left == right;
    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto leftShaped = shapeChannel(left[index], 0);
        const auto rightShaped = mono ? leftShaped : shapeChannel(right[index], 1);

        // One linked stereo correction: observe the summed dry/wet energy
        // across both channels so Auto Gain reacts to overall program
        // loudness rather than drifting the stereo image.
        const auto linkedDry = mono ? leftShaped.dry : 0.5f * (leftShaped.dry + rightShaped.dry);
        const auto linkedWet = mono ? leftShaped.wet : 0.5f * (leftShaped.wet + rightShaped.wet);
        levelMatcher.observe(linkedDry, linkedWet);
        const auto compensation = levelMatcher.processGain(parameters.autoGain);

        const auto finishChannel = [this, compensation](const ShapedSample& shaped) noexcept {
            const auto compensatedWet = multiplyFinite(shaped.wet, compensation);
            const auto mixed = shaped.dry * (1.0f - parameters.mix) + compensatedWet * parameters.mix;
            return multiplyFinite(mixed, dbToGain(parameters.outputDb));
        };

        left[index] = finishChannel(leftShaped);
        if (!mono)
            right[index] = finishChannel(rightShaped);
    }
}

} // namespace yinyeng
