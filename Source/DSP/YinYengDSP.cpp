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
}

void Processor::prepare(double, std::size_t) {
    for (auto& engine : harmonicEngines)
        engine.prepare(48000.0);
    reset();
}

void Processor::reset() {
    for (auto& engine : harmonicEngines)
        engine.reset();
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

float Processor::processSample(float input, int channel) noexcept {
    const auto dry = multiplyFinite(input, dbToGain(parameters.inputDb));
    const auto wet = parameters.yin == 0.0f && parameters.yang == 0.0f
        ? dry
        : harmonicEngines[static_cast<std::size_t>(channel)].process(dry, channel);
    const auto mixed = dry * (1.0f - parameters.mix) + wet * parameters.mix;
    return multiplyFinite(mixed, dbToGain(parameters.outputDb));
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr || parameters.bypass)
        return;

    const auto mono = left == right;
    for (std::size_t index = 0; index < numSamples; ++index) {
        left[index] = processSample(left[index], 0);
        if (!mono)
            right[index] = processSample(right[index], 1);
    }
}

} // namespace yinyeng
