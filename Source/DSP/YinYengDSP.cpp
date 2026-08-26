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

void Processor::prepare(double newSampleRate, std::size_t newMaxBlockSize) {
    sampleRate = std::max(1.0, newSampleRate);
    maxBlockSize = newMaxBlockSize;
    lowL.setCutoff(180.0f, sampleRate);
    lowR.setCutoff(180.0f, sampleRate);
    highL.setCutoff(4800.0f, sampleRate);
    highR.setCutoff(4800.0f, sampleRate);
    tapeL.setCutoff(12000.0f, sampleRate);
    tapeR.setCutoff(12000.0f, sampleRate);
    for (auto& filter : tapeBandsL) filter.setCutoff(12000.0f, sampleRate);
    for (auto& filter : tapeBandsR) filter.setCutoff(12000.0f, sampleRate);
    reset();
}

void Processor::reset() {
    lowL.reset(); lowR.reset(); highL.reset(); highR.reset(); tapeL.reset(); tapeR.reset();
    previousInputL = previousInputR = 0.0f;
    smoothedYin = smoothedYang = smoothedTape = 0.0f;
    smoothedWet = parameters.dryWet;
    antiAliasL.fill(0.0f);
    antiAliasR.fill(0.0f);
    antiAliasIndexL = antiAliasIndexR = 0;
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
    parameters.oversampling = parameters.oversampling >= 4 ? 4 : 2;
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
    }
    // Curve adds an odd-symmetric contour without moving Yin into Yang's even-order role.
    const auto contour = curve * 0.22f * input * input * (input >= 0.0f ? 1.0f : -1.0f);
    const auto shaped = std::clamp(base + contour * amount, -1.5f, 1.5f);
    return input + amount * (shaped - input);
}

float Processor::yang(float input, float amount) const noexcept {
    if (amount <= 0.0001f) return input;
    const auto drive = 1.0f + amount * 19.0f;
    float shaped = input;
    switch (parameters.yangAlgorithm) {
        case DistortionAlgorithm::softClip:
            shaped = std::tanh(input * drive);
            break;
        case DistortionAlgorithm::waveFold: {
            const auto x = input * drive;
            shaped = std::abs(std::fmod(x + 1.0f, 4.0f) - 2.0f) - 1.0f;
            break;
        }
        case DistortionAlgorithm::bitCrush: {
            const auto steps = 8.0f + (1.0f - amount) * 248.0f;
            shaped = std::round(std::clamp(input * drive, -1.0f, 1.0f) * steps) / steps;
            break;
        }
        case DistortionAlgorithm::rectify:
            shaped = std::abs(input * drive) * (input < 0.0f ? -0.35f : 1.0f);
            shaped = std::tanh(shaped);
            break;
    }
    return input + parameters.yangMix * amount * (shaped - input);
}

float Processor::tape(float input, float amount, float& state, OnePole& filter) const noexcept {
    if (amount <= 0.0001f) return input;
    const auto biased = input + parameters.tapeBias * 0.08f;
    const auto saturated = std::tanh(biased * (1.0f + amount * 7.0f));
    const auto filtered = filter.process(saturated);
    // A slow state term approximates hysteresis/flux memory without allocations.
    state = state * (0.995f - amount * 0.002f) + filtered * (0.005f + amount * 0.002f);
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

float Processor::antiAlias(float input, bool leftChannel) noexcept {
    // Symmetric 7-tap half-band-ish FIR. At the oversampled rate this removes
    // the highest images before decimation while keeping the RT path bounded.
    constexpr std::array<float, 7> taps { 0.02f, 0.10f, 0.23f, 0.30f, 0.23f, 0.10f, 0.02f };
    auto& history = leftChannel ? antiAliasL : antiAliasR;
    auto& index = leftChannel ? antiAliasIndexL : antiAliasIndexR;
    history[index] = input;
    float output = 0.0f;
    for (std::size_t tap = 0; tap < taps.size(); ++tap) {
        const auto position = (index + taps.size() - tap) % taps.size();
        output += taps[tap] * history[position];
    }
    index = (index + 1) % taps.size();
    return output;
}

float Processor::processSample(float input, bool leftChannel, float& previousInput) {
    const auto inputGain = dbToGain(parameters.inputTrimDb);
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
        auto& tapeState = leftChannel ? tapeL.state : tapeR.state;
        auto& tapeFilter = leftChannel ? tapeL : tapeR;
        processed = processBand(dry, smoothedYin, smoothedYang, tapeState, tapeFilter);
    }
    previousInput = dry;
    const auto mixed = dry + smoothedWet * (processed - dry);
    return clampFinite(mixed * dbToGain(parameters.outputTrimDb));
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr) return;
    const auto mono = left == right;
    numSamples = std::min(numSamples, maxBlockSize == 0 ? numSamples : maxBlockSize);
    const auto nonlinearActive = parameters.yinEffect > 0.0001f
                              || parameters.yangDrive > 0.0001f
                              || parameters.tapeDrive > 0.0001f;
    const auto factor = nonlinearActive ? (parameters.oversampling >= 4 ? 4 : 2) : 1;
    // Smooth once per sub-sample, before processing L/R, so identical stereo
    // input remains bit-identical on both channels.
    const auto smoothing = static_cast<float>(1.0 - std::exp(-1.0 / (0.010 * sampleRate)));
    for (std::size_t i = 0; i < numSamples; ++i) {
        const auto inL = left[i];
        const auto inR = right[i];
        const auto startL = previousInputL;
        const auto startR = previousInputR;
        float outL = 0.0f, outR = 0.0f;
        for (int sub = 0; sub < factor; ++sub) {
            smoothedYin += smoothing * (parameters.yinEffect - smoothedYin);
            smoothedYang += smoothing * (parameters.yangDrive - smoothedYang);
            smoothedTape += smoothing * (parameters.tapeDrive - smoothedTape);
            smoothedWet += smoothing * (parameters.dryWet - smoothedWet);
            const auto fraction = static_cast<float>(sub + 1) / static_cast<float>(factor);
            const auto upL = startL + (inL - startL) * fraction;
            const auto processedL = processSample(upL, true, previousInputL);
            outL += nonlinearActive ? antiAlias(processedL, true) : processedL;
            if (mono) {
                outR = outL;
            } else {
                const auto upR = startR + (inR - startR) * fraction;
                const auto processedR = processSample(upR, false, previousInputR);
                outR += nonlinearActive ? antiAlias(processedR, false) : processedR;
            }
        }
        previousInputL = inL;
        if (!mono) previousInputR = inR;
        left[i] = outL / static_cast<float>(factor);
        if (!mono) right[i] = outR / static_cast<float>(factor);
    }
}

} // namespace yinyeng
