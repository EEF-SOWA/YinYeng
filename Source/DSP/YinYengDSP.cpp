#include "DSP/YinYengDSP.h"

#include <limits>

namespace yinyeng {

void Processor::OnePole::setCutoff(float cutoffHz, double sampleRate) {
    const auto safeRate = std::max(1.0, sampleRate);
    const auto cutoff = std::clamp(static_cast<double>(cutoffHz), 1.0, safeRate * 0.45);
    coefficient = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * cutoff / safeRate));
}

float Processor::OnePole::process(float input) noexcept {
    state += coefficient * (input - state);
    return state;
}

void Processor::DcBlocker::setCutoff(float cutoffHz, double sampleRate) {
    const auto safeRate = std::max(1.0, sampleRate);
    coefficient = static_cast<float>(std::exp(-2.0 * 3.14159265358979323846
                                               * std::max(1.0f, cutoffHz) / safeRate));
}

float Processor::DcBlocker::process(float input) noexcept {
    const auto output = input - previousInput + coefficient * previousOutput;
    previousInput = input;
    previousOutput = output;
    return output;
}

void Processor::prepare(double newSampleRate, std::size_t newMaxBlockSize) {
    sampleRate = std::max(1.0, newSampleRate);
    (void) newMaxBlockSize;
    lowL.setCutoff(180.0f, sampleRate);
    lowR.setCutoff(180.0f, sampleRate);
    highL.setCutoff(4800.0f, sampleRate);
    highR.setCutoff(4800.0f, sampleRate);
    tapeL.setCutoff(12000.0f, sampleRate);
    tapeR.setCutoff(12000.0f, sampleRate);
    for (auto& filter : tapeBandsL) filter.setCutoff(12000.0f, sampleRate);
    for (auto& filter : tapeBandsR) filter.setCutoff(12000.0f, sampleRate);
    dcBlockL.setCutoff(12.0f, sampleRate);
    dcBlockR.setCutoff(12.0f, sampleRate);
    reset();
}

void Processor::reset() {
    lowL.reset(); lowR.reset(); highL.reset(); highR.reset(); tapeL.reset(); tapeR.reset();
    dcBlockL.reset(); dcBlockR.reset();
    smoothedYin = parameters.yinEffect;
    smoothedYang = parameters.yangDrive;
    smoothedTape = parameters.tapeDrive;
    smoothedWet = parameters.dryWet;
    tapeStateL = tapeStateR = 0.0f;
    tapeBandStatesL.fill(0.0f);
    tapeBandStatesR.fill(0.0f);
    for (auto& filter : tapeBandsL) filter.reset();
    for (auto& filter : tapeBandsR) filter.reset();
}

void Processor::setParameters(const Parameters& newParameters) {
    parameters = newParameters;
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    parameters.inputTrimDb = std::clamp(finiteOr(parameters.inputTrimDb, 0.0f), -24.0f, 24.0f);
    parameters.yinEffect = std::clamp(finiteOr(parameters.yinEffect, 0.0f), 0.0f, 1.0f);
    parameters.yinCurve = std::clamp(finiteOr(parameters.yinCurve, 0.0f), -1.0f, 1.0f);
    parameters.yangDrive = std::clamp(finiteOr(parameters.yangDrive, 0.0f), 0.0f, 1.0f);
    parameters.yangMix = std::clamp(finiteOr(parameters.yangMix, 0.0f), 0.0f, 1.0f);
    parameters.tapeDrive = std::clamp(finiteOr(parameters.tapeDrive, 0.0f), 0.0f, 1.0f);
    parameters.tapeBias = std::clamp(finiteOr(parameters.tapeBias, 0.0f), -1.0f, 1.0f);
    parameters.tapeMix = std::clamp(finiteOr(parameters.tapeMix, 0.0f), 0.0f, 1.0f);
    parameters.outputTrimDb = std::clamp(finiteOr(parameters.outputTrimDb, 0.0f), -24.0f, 24.0f);
    parameters.dryWet = std::clamp(finiteOr(parameters.dryWet, 1.0f), 0.0f, 1.0f);
    inputGain = dbToGain(parameters.inputTrimDb);
    outputGain = dbToGain(parameters.outputTrimDb);
}

float Processor::dbToGain(float db) noexcept {
    return std::pow(10.0f, std::clamp(db, -60.0f, 24.0f) / 20.0f);
}

float Processor::clampFinite(float value) noexcept {
    if (!std::isfinite(value)) return 0.0f;
    return std::clamp(value, -4.0f, 4.0f);
}

float Processor::yin(float input, float amount) const noexcept {
    const auto curve = parameters.yinCurve;
    const auto drive = 1.0f + amount * 5.0f;
    float base = input;
    switch (parameters.yinAlgorithm) {
        case YinAlgorithm::softSaturation:
            base = std::tanh(input * drive) / std::tanh(drive);
            break;
        case YinAlgorithm::cubic: {
            const auto x = std::clamp(input * drive, -1.0f, 1.0f);
            base = 1.5f * x - 0.5f * x * x * x;
            break;
        }
        case YinAlgorithm::sineShape:
            base = std::sin(std::clamp(input * drive,
                                       -0.5f * 3.14159265358979323846f,
                                        0.5f * 3.14159265358979323846f));
            break;
        case YinAlgorithm::chebyshev3: {
            // T3(x) = 4x^3 - 3x isolates a third-order, odd-symmetric contour.
            // Blend it with the driven input so low settings retain the fundamental.
            const auto x = std::clamp(input * (1.0f + amount * 2.0f), -1.0f, 1.0f);
            const auto third = 4.0f * x * x * x - 3.0f * x;
            base = x * (1.0f - amount * 0.45f) + third * (amount * 0.45f);
            break;
        }
    }
    // Curve adds an odd-symmetric contour without moving Yin into Yang's even-order role.
    const auto contour = curve * 0.22f * input * input * (input >= 0.0f ? 1.0f : -1.0f);
    const auto shaped = std::clamp(base + contour * amount, -1.5f, 1.5f);
    return input + amount * (shaped - input);
}

float Processor::yang(float input, float amount) const noexcept {
    if (amount <= 0.0001f) return input;
    const auto drive = 1.0f + amount * 9.0f;
    const auto polarity = parameters.tapeBias < -0.001f ? -1.0f : 1.0f;
    const auto asymmetry = 0.10f + std::abs(parameters.tapeBias) * 0.24f;
    float evenComponent = 0.0f;
    switch (parameters.yangAlgorithm) {
        case DistortionAlgorithm::softClip: {
            // Extract the even component of a biased transfer curve. This makes
            // Yang's second-order role explicit instead of relying on accidental bias.
            const auto bias = polarity * asymmetry;
            const auto offset = std::tanh(drive * bias);
            const auto positive = std::tanh(drive * (input + bias)) - offset;
            const auto negative = std::tanh(drive * (-input + bias)) - offset;
            evenComponent = 0.5f * (positive + negative);
            break;
        }
        case DistortionAlgorithm::waveFold: {
            const auto magnitude = std::abs(input) * (1.0f + amount * 5.0f);
            evenComponent = polarity * (2.0f / 3.14159265358979323846f)
                          * std::asin(std::sin(magnitude * 3.14159265358979323846f * 0.5f));
            break;
        }
        case DistortionAlgorithm::bitCrush: {
            const auto steps = 10.0f + (1.0f - amount) * 118.0f;
            const auto magnitude = std::clamp(std::abs(input) * (1.0f + amount * 2.5f), 0.0f, 1.0f);
            const auto quantized = std::round(magnitude * steps) / steps;
            evenComponent = polarity * (quantized - magnitude * 0.35f);
            break;
        }
        case DistortionAlgorithm::rectify: {
            const auto normalized = std::max(0.001f, std::tanh(drive));
            evenComponent = polarity * std::tanh(std::abs(input) * drive) / normalized;
            break;
        }
    }
    const auto evenGain = parameters.yangMix * amount * (0.55f + 0.20f * std::abs(parameters.tapeBias));
    return input + evenGain * evenComponent;
}

float Processor::tape(float input, float amount, float& state, OnePole& filter) const noexcept {
    if (amount <= 0.0001f) return input;
    // Keep the Yin body path strictly odd-symmetric. The legacy tapeBias
    // parameter now belongs exclusively to Yang's even-order asymmetry control.
    const auto saturated = std::tanh(input * (1.0f + amount * 7.0f));
    const auto filtered = filter.process(saturated);
    // Rate-invariant flux memory: changing the plug-in oversampling factor no
    // longer changes the apparent tape time constant.
    const auto timeSeconds = 0.0042 - static_cast<double>(amount) * 0.0012;
    const auto memoryBlend = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * timeSeconds)));
    state += memoryBlend * (filtered - state);
    const auto withMemory = saturated * 0.82f + state * 0.18f;
    return input + parameters.tapeMix * amount * (withMemory - input);
}

float Processor::processBand(float input, float yinAmount, float yangAmount,
                             float& tapeState, OnePole& tapeFilter) const {
    auto value = yin(input, yinAmount);
    value = yang(value, yangAmount);
    value = tape(value, smoothedTape, tapeState, tapeFilter);
    return clampFinite(value);
}

float Processor::processSample(float input, bool leftChannel) {
    const auto dry = input * inputGain;

    auto processed = dry;
    if (parameters.multiband) {
        auto& low = leftChannel ? lowL : lowR;
        auto& high = leftChannel ? highL : highR;
        const auto lowBand = low.process(dry);
        const auto highMid = high.process(dry);
        const auto midBand = highMid - lowBand;
        const auto highBand = dry - highMid;
        auto& tapeStates = leftChannel ? tapeBandStatesL : tapeBandStatesR;
        auto& tapeFilters = leftChannel ? tapeBandsL : tapeBandsR;
        processed = processBand(lowBand, smoothedYin * 0.8f, smoothedYang * 0.6f, tapeStates[0], tapeFilters[0])
                  + processBand(midBand, smoothedYin, smoothedYang, tapeStates[1], tapeFilters[1])
                  + processBand(highBand, smoothedYin * 0.6f, smoothedYang * 0.8f, tapeStates[2], tapeFilters[2]);
    } else {
        auto& tapeState = leftChannel ? tapeStateL : tapeStateR;
        auto& tapeFilter = leftChannel ? tapeL : tapeR;
        processed = processBand(dry, smoothedYin, smoothedYang, tapeState, tapeFilter);
    }
    // Remove only the nonlinear delta's DC. The dry path, including sub-bass,
    // remains sample-accurate and untouched by the blocker.
    auto& dcBlocker = leftChannel ? dcBlockL : dcBlockR;
    const auto nonlinearDelta = dcBlocker.process(processed - dry);
    const auto mixed = dry + smoothedWet * nonlinearDelta;
    return clampFinite(mixed * outputGain);
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr) return;
    const auto mono = left == right;
    const auto smoothing = static_cast<float>(1.0 - std::exp(-1.0 / (0.010 * sampleRate)));
    for (std::size_t i = 0; i < numSamples; ++i) {
        // Advance smoothing once per sample before L/R so identical stereo stays identical.
        smoothedYin += smoothing * (parameters.yinEffect - smoothedYin);
        smoothedYang += smoothing * (parameters.yangDrive - smoothedYang);
        smoothedTape += smoothing * (parameters.tapeDrive - smoothedTape);
        smoothedWet += smoothing * (parameters.dryWet - smoothedWet);
        left[i] = processSample(left[i], true);
        if (!mono) right[i] = processSample(right[i], false);
    }
}

} // namespace yinyeng
