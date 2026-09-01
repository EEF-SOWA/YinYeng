#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void setParameter(juce::AudioProcessor& processor, const juce::String& id, float plainValue) {
    for (auto* parameter : processor.getParameters()) {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged != nullptr && ranged->getParameterID() == id) {
            ranged->setValueNotifyingHost(ranged->convertTo0to1(plainValue));
            return;
        }
    }
    require(false, "required plug-in parameter was not found");
}

float toneMagnitude(const std::vector<float>& values, std::size_t start,
                    std::size_t count, float frequency, float sampleRate) {
    double real = 0.0;
    double imaginary = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto phase = 2.0 * juce::MathConstants<double>::pi * frequency
                         * static_cast<double>(i) / sampleRate;
        real += static_cast<double>(values[start + i]) * std::cos(phase);
        imaginary -= static_cast<double>(values[start + i]) * std::sin(phase);
    }
    return static_cast<float>(2.0 * std::sqrt(real * real + imaginary * imaginary)
                              / static_cast<double>(count));
}

struct RenderResult {
    std::vector<float> samples;
    int latency = 0;
};

RenderResult render(int oversamplingChoice) {
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr std::size_t warmup = 8192;
    constexpr std::size_t analysis = 8192;
    constexpr float frequency = 18750.0f;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setRateAndBufferSizeDetails(sampleRate, blockSize);
    processor->prepareToPlay(sampleRate, blockSize);
    setParameter(*processor, "yinEffect", 0.0f);
    setParameter(*processor, "yangDrive", 1.0f);
    setParameter(*processor, "yangMix", 1.0f);
    setParameter(*processor, "tapeDrive", 0.0f);
    setParameter(*processor, "dryWet", 1.0f);
    setParameter(*processor, "oversampling", static_cast<float>(oversamplingChoice));

    RenderResult result;
    result.samples.resize(warmup + analysis);
    result.latency = processor->getLatencySamples();
    juce::MidiBuffer midi;
    for (std::size_t offset = 0; offset < result.samples.size(); offset += blockSize) {
        const auto count = static_cast<int>(std::min<std::size_t>(blockSize,
                                                                  result.samples.size() - offset));
        juce::AudioBuffer<float> block(2, count);
        for (int sample = 0; sample < count; ++sample) {
            const auto index = offset + static_cast<std::size_t>(sample);
            const auto input = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi
                                                * frequency * static_cast<float>(index)
                                                / static_cast<float>(sampleRate));
            block.setSample(0, sample, input);
            block.setSample(1, sample, input);
        }
        processor->processBlock(block, midi);
        for (int sample = 0; sample < count; ++sample) {
            require(std::isfinite(block.getSample(0, sample)),
                    "oversampled plug-in output became non-finite");
            require(std::abs(block.getSample(0, sample) - block.getSample(1, sample)) < 1.0e-5f,
                    "oversampled stereo channels diverged");
            result.samples[offset + static_cast<std::size_t>(sample)] = block.getSample(0, sample);
        }
    }
    processor->releaseResources();
    return result;
}

float renderOversamplingSwitches(int channels) {
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 256;
    constexpr int warmupBlocks = 32;
    constexpr int testBlocks = 28;
    constexpr float frequency = 997.0f;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setPlayConfigDetails(channels, channels, sampleRate, blockSize);
    processor->prepareToPlay(sampleRate, blockSize);
    setParameter(*processor, "yinEffect", 0.75f);
    setParameter(*processor, "yinCurve", 0.25f);
    setParameter(*processor, "yangDrive", 0.8f);
    setParameter(*processor, "yangMix", 0.75f);
    setParameter(*processor, "tapeDrive", 0.7f);
    setParameter(*processor, "tapeMix", 0.65f);
    setParameter(*processor, "dryWet", 1.0f);
    setParameter(*processor, "multiband", 1.0f);
    setParameter(*processor, "oversampling", 0.0f);

    juce::MidiBuffer midi;
    std::size_t sampleIndex = 0;
    float previous = 0.0f;
    float stableMaximumStep = 0.0f;
    float transitionMaximumStep = 0.0f;
    for (int blockIndex = 0; blockIndex < warmupBlocks + testBlocks; ++blockIndex) {
        if (blockIndex == warmupBlocks)
            setParameter(*processor, "oversampling", 1.0f);
        if (blockIndex == warmupBlocks + 8)
            setParameter(*processor, "oversampling", 0.0f);
        if (blockIndex == warmupBlocks + 16)
            setParameter(*processor, "oversampling", 1.0f);
        if (blockIndex == warmupBlocks + 17)
            setParameter(*processor, "oversampling", 0.0f);

        juce::AudioBuffer<float> block(channels, blockSize);
        for (int sample = 0; sample < blockSize; ++sample, ++sampleIndex) {
            const auto input = 0.24f * std::sin(2.0f * juce::MathConstants<float>::pi
                                                * frequency * static_cast<float>(sampleIndex)
                                                / static_cast<float>(sampleRate));
            for (int channel = 0; channel < channels; ++channel)
                block.setSample(channel, sample, input);
        }
        processor->processBlock(block, midi);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto value = block.getSample(0, sample);
            require(std::isfinite(value), "oversampling transition produced non-finite output");
            if (channels == 2)
                require(std::abs(value - block.getSample(1, sample)) < 1.0e-5f,
                        "oversampling transition made stereo channels diverge");
            const auto step = std::abs(value - previous);
            if (blockIndex >= warmupBlocks - 4 && blockIndex < warmupBlocks)
                stableMaximumStep = std::max(stableMaximumStep, step);
            const auto relativeBlock = blockIndex - warmupBlocks;
            const auto inFullForwardFade = relativeBlock >= 0 && relativeBlock < 4;
            const auto inFullReverseFade = relativeBlock >= 8 && relativeBlock < 12;
            const auto inRapidReversal = relativeBlock >= 16 && relativeBlock < 21;
            if (inFullForwardFade || inFullReverseFade || inRapidReversal)
                transitionMaximumStep = std::max(transitionMaximumStep, step);
            previous = value;
        }
    }
    processor->releaseResources();
    require(transitionMaximumStep <= stableMaximumStep * 1.15f + 0.01f,
            "oversampling transition introduced an audible discontinuity");
    return transitionMaximumStep;
}

void testOversizedHostBlock() {
    constexpr double sampleRate = 48000.0;
    constexpr int preparedBlockSize = 64;
    constexpr int oversizedBlockSize = 9000;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setPlayConfigDetails(2, 2, sampleRate, preparedBlockSize);
    processor->prepareToPlay(sampleRate, preparedBlockSize);
    setParameter(*processor, "yinEffect", 0.8f);
    setParameter(*processor, "yangDrive", 0.8f);
    setParameter(*processor, "yangMix", 0.8f);
    setParameter(*processor, "oversampling", 1.0f);

    juce::AudioBuffer<float> block(2, oversizedBlockSize);
    for (int sample = 0; sample < oversizedBlockSize; ++sample) {
        const auto input = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi
                                           * 431.0f * static_cast<float>(sample)
                                           / static_cast<float>(sampleRate));
        block.setSample(0, sample, input);
        block.setSample(1, sample, input);
    }
    juce::MidiBuffer midi;
    processor->processBlock(block, midi);
    for (int sample = 0; sample < oversizedBlockSize; ++sample) {
        require(std::isfinite(block.getSample(0, sample)),
                "oversized host block produced non-finite output");
        require(std::abs(block.getSample(0, sample) - block.getSample(1, sample)) < 1.0e-5f,
                "oversized host block made stereo channels diverge");
    }
    processor->releaseResources();
}
}

int main() {
    constexpr std::size_t warmup = 8192;
    constexpr std::size_t analysis = 8192;
    const auto twoX = render(0);
    const auto fourX = render(1);
    require(twoX.latency > 0 && fourX.latency > 0, "oversampling latency was not reported");
    require(twoX.latency == fourX.latency, "host latency changed between 2x and 4x modes");

    // The even-order product at 37.5 kHz aliases to 10.5 kHz at the host rate.
    const auto alias2x = toneMagnitude(twoX.samples, warmup, analysis, 10500.0f, 48000.0f);
    const auto alias4x = toneMagnitude(fourX.samples, warmup, analysis, 10500.0f, 48000.0f);
    require(std::isfinite(alias2x) && std::isfinite(alias4x),
            "alias measurement was non-finite");
    require(alias4x <= alias2x * 0.95f,
            "4x oversampling did not reduce measured alias energy");

    const auto stereoSwitchStep = renderOversamplingSwitches(2);
    const auto monoSwitchStep = renderOversamplingSwitches(1);
    testOversizedHostBlock();

    std::cout << "PASS: plug-in 2x/4x oversampling, fixed latency, finite stereo, "
                 "click-safe switching; alias2x=" << alias2x << ", alias4x=" << alias4x
              << ", stereoSwitchMaxStep=" << stereoSwitchStep
              << ", monoSwitchMaxStep=" << monoSwitchStep << '\n';
    return EXIT_SUCCESS;
}
