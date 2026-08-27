#include "PluginProcessor.h"

#include <cmath>

namespace {
float getParam(const juce::AudioProcessorValueTreeState& state, const char* id) {
    if (const auto* value = state.getRawParameterValue(id))
        return value->load();
    return 0.0f;
}
}

YinYengAudioProcessor::QualityPath::QualityPath(std::size_t oversamplingStages)
    : stages(oversamplingStages),
      oversampler(2, oversamplingStages,
                  juce::dsp::Oversampling<float>::FilterType::filterHalfBandFIREquiripple, true) {}

void YinYengAudioProcessor::QualityPath::prepare(double sampleRate, int maxBlockSize, int channels) {
    oversampler.initProcessing(static_cast<std::size_t>(maxBlockSize));
    latencySamples = static_cast<int>(std::ceil(oversampler.getLatencyInSamples()));

    scratch.setSize(channels, maxBlockSize, false, false, true);
    compensationDelay.prepare({ sampleRate, static_cast<juce::uint32>(maxBlockSize),
                                static_cast<juce::uint32>(channels) });
    dsp.prepare(sampleRate * static_cast<double>(1u << stages),
                static_cast<std::size_t>(maxBlockSize) * (1u << stages));
    processCalls = 0;
    reset();
}

void YinYengAudioProcessor::QualityPath::reset() {
    oversampler.reset();
    compensationDelay.reset();
    dsp.reset();
}

void YinYengAudioProcessor::QualityPath::process(const juce::AudioBuffer<float>& input,
                                                  juce::AudioBuffer<float>& output,
                                                  int numSamples, int channels,
                                                  const yinyeng::Parameters& values) {
    ++processCalls;
    for (int channel = 0; channel < channels; ++channel)
        scratch.copyFrom(channel, 0, input, channel, 0, numSamples);

    auto block = juce::dsp::AudioBlock<float>(scratch)
                     .getSubsetChannelBlock(0, static_cast<std::size_t>(channels))
                     .getSubBlock(0, static_cast<std::size_t>(numSamples));
    auto oversampled = oversampler.processSamplesUp(block);
    dsp.setParameters(values);
    auto* left = oversampled.getChannelPointer(0);
    auto* right = channels > 1 ? oversampled.getChannelPointer(1) : left;
    dsp.processStereo(left, right, oversampled.getNumSamples());
    oversampler.processSamplesDown(block);

    compensationDelay.setDelay(static_cast<float>(compensationSamples));
    for (int channel = 0; channel < channels; ++channel) {
        auto* source = scratch.getReadPointer(channel);
        auto* destination = output.getWritePointer(channel);
        for (int sample = 0; sample < numSamples; ++sample) {
            compensationDelay.pushSample(channel, source[sample]);
            destination[sample] = compensationDelay.popSample(channel);
        }
    }
}

YinYengAudioProcessor::YinYengAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()) {}

juce::AudioProcessorValueTreeState::ParameterLayout YinYengAudioProcessor::createParameterLayout() {
    using Float = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> result;
    result.push_back(std::make_unique<Float>("yin", "Yin", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>("yang", "Yang", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>("input", "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<Float>("mix", "Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f));
    result.push_back(std::make_unique<Float>("output", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<juce::AudioParameterBool>("autoGain", "Auto Gain", true));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("quality", "Quality", juce::StringArray { "Eco", "Normal", "High" }, 1));
    result.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Bypass", false));
    return { result.begin(), result.end() };
}

void YinYengAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const auto blockSize = juce::jmax(1, samplesPerBlock);
    const auto channels = juce::jmax(1, getTotalNumInputChannels());
    auto maximumLatency = 0;
    for (auto* path : qualityPaths) {
        path->prepare(sampleRate, blockSize, channels);
        maximumLatency = juce::jmax(maximumLatency, path->latencySamples);
    }
    for (auto* path : qualityPaths)
        path->compensationSamples = maximumLatency - path->latencySamples;

    inputScratch.setSize(channels, blockSize, false, false, true);
    outputScratch.setSize(channels, blockSize, false, false, true);
    transitionScratch.setSize(channels, blockSize, false, false, true);
    qualityWarmupScratch.setSize(channels, blockSize, false, false, true);
    primingScratch.setSize(channels, blockSize, false, false, true);
    inputHistoryCapacity = blockSize + maximumLatency + juce::roundToInt(sampleRate * 0.015);
    inputHistory.setSize(channels, inputHistoryCapacity, false, false, true);
    inputHistoryWritePosition = 0;
    inputHistorySize = 0;
    activeQuality = qualityIndex(getParam(parameters, "quality"));
    transitionFrom = activeQuality;
    transitionTo = activeQuality;
    transitionSamples = juce::jmax(1, juce::roundToInt(sampleRate * 0.015));
    transitionPosition = 0;
    pendingQuality = -1;
    crossfadingQuality = false;
    setLatencySamples(maximumLatency);
}

void YinYengAudioProcessor::releaseResources() {
    for (auto* path : qualityPaths)
        path->reset();
}

bool YinYengAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& main = layouts.getMainOutputChannelSet();
    return (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo())
        && main == layouts.getMainInputChannelSet();
}

void YinYengAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const auto values = currentParameters();
    const auto channels = juce::jmin(buffer.getNumChannels(), inputScratch.getNumChannels());
    const auto totalSamples = buffer.getNumSamples();
    if (channels == 0 || totalSamples == 0)
        return;

    const auto preparedBlockSize = inputScratch.getNumSamples();
    for (int offset = 0; offset < totalSamples; offset += preparedBlockSize) {
        const auto samples = juce::jmin(preparedBlockSize, totalSamples - offset);
        for (int channel = 0; channel < channels; ++channel)
            inputScratch.copyFrom(channel, 0, buffer, channel, offset, samples);
        processChunk(buffer, offset, samples, channels, values);
    }
}

void YinYengAudioProcessor::processChunk(juce::AudioBuffer<float>& buffer, int bufferOffset,
                                         int samples, int channels, const yinyeng::Parameters& values) {
    const auto requestedQuality = qualityIndex(getParam(parameters, "quality"));
    if (!crossfadingQuality && requestedQuality != activeQuality)
        startQualityTransition(requestedQuality, values);
    else if (crossfadingQuality) {
        if (requestedQuality == transitionTo) {
            pendingQuality = -1;
        } else if (requestedQuality == transitionFrom) {
            std::swap(transitionFrom, transitionTo);
            transitionPosition = transitionSamples - transitionPosition;
            pendingQuality = -1;
        } else {
            // Keep the two currently audible paths running through their
            // completed equal-power fade. A third request is queued instead
            // of replacing either component mid-transition.
            pendingQuality = requestedQuality;
        }
    }

    const auto fromQuality = crossfadingQuality ? transitionFrom : activeQuality;
    const auto toQuality = crossfadingQuality ? transitionTo : activeQuality;

    qualityPaths[static_cast<std::size_t>(fromQuality)]->process(inputScratch, outputScratch, samples, channels, values);
    if (!crossfadingQuality) {
        for (int channel = 0; channel < channels; ++channel)
            buffer.copyFrom(channel, bufferOffset, outputScratch, channel, 0, samples);
        appendInputHistory(samples, channels);
        return;
    }

    qualityPaths[static_cast<std::size_t>(toQuality)]->process(inputScratch, transitionScratch, samples, channels, values);
    auto transitionEndedAt = samples;
    for (int sample = 0; sample < samples; ++sample) {
        const auto fraction = static_cast<float>(transitionPosition) / static_cast<float>(transitionSamples);
        // Literal sin/cos gains preserve signal power. Correlated path outputs can
        // peak by up to 3 dB at the midpoint, so the internal float mix retains
        // headroom and is left for the existing output gain stage to manage.
        const auto [fromGain, toGain] = equalPowerGains(fraction);
        for (int channel = 0; channel < channels; ++channel)
            outputScratch.setSample(channel, sample, outputScratch.getSample(channel, sample) * fromGain
                                                + transitionScratch.getSample(channel, sample) * toGain);
        if (++transitionPosition >= transitionSamples) {
            activeQuality = transitionTo;
            crossfadingQuality = false;
            if (pendingQuality == activeQuality)
                pendingQuality = -1;
            transitionEndedAt = sample + 1;
            break;
        }
    }
    if (!crossfadingQuality) {
        for (int sample = transitionEndedAt; sample < samples; ++sample) {
            for (int channel = 0; channel < channels; ++channel)
                outputScratch.setSample(channel, sample, transitionScratch.getSample(channel, sample));
        }
    }

    for (int channel = 0; channel < channels; ++channel)
        buffer.copyFrom(channel, bufferOffset, outputScratch, channel, 0, samples);
    appendInputHistory(samples, channels);

    if (!crossfadingQuality && pendingQuality >= 0) {
        const auto nextQuality = pendingQuality;
        pendingQuality = -1;
        startQualityTransition(nextQuality, values);
    }
}

int YinYengAudioProcessor::qualityIndex(float value) noexcept {
    return juce::jlimit(0, 2, juce::roundToInt(value));
}

yinyeng::Parameters YinYengAudioProcessor::currentParameters() const {
    yinyeng::Parameters values;
    values.yin = getParam(parameters, "yin");
    values.yang = getParam(parameters, "yang");
    values.inputDb = getParam(parameters, "input");
    values.mix = getParam(parameters, "mix");
    values.outputDb = getParam(parameters, "output");
    values.autoGain = getParam(parameters, "autoGain") >= 0.5f;
    values.bypass = getParam(parameters, "bypass") >= 0.5f;
    return values;
}

std::pair<float, float> YinYengAudioProcessor::equalPowerGains(float fraction) noexcept {
    const auto angle = juce::MathConstants<float>::halfPi * juce::jlimit(0.0f, 1.0f, fraction);
    return { std::cos(angle), std::sin(angle) };
}

void YinYengAudioProcessor::appendInputHistory(int numSamples, int channels) {
    for (int sample = 0; sample < numSamples; ++sample) {
        for (int channel = 0; channel < channels; ++channel)
            inputHistory.setSample(channel, inputHistoryWritePosition, inputScratch.getSample(channel, sample));
        inputHistoryWritePosition = (inputHistoryWritePosition + 1) % inputHistoryCapacity;
        inputHistorySize = juce::jmin(inputHistorySize + 1, inputHistoryCapacity);
    }
}

void YinYengAudioProcessor::primeQualityPath(int quality, int channels, const yinyeng::Parameters& values) {
    auto& path = *qualityPaths[static_cast<std::size_t>(quality)];
    path.reset();
    auto readPosition = (inputHistoryWritePosition - inputHistorySize + inputHistoryCapacity) % inputHistoryCapacity;
    auto remaining = inputHistorySize;
    while (remaining > 0) {
        const auto samples = juce::jmin(remaining, primingScratch.getNumSamples());
        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < samples; ++sample)
                primingScratch.setSample(channel, sample,
                                        inputHistory.getSample(channel, (readPosition + sample) % inputHistoryCapacity));
        path.process(primingScratch, qualityWarmupScratch, samples, channels, values);
        readPosition = (readPosition + samples) % inputHistoryCapacity;
        remaining -= samples;
    }
}

void YinYengAudioProcessor::startQualityTransition(int requestedQuality, const yinyeng::Parameters& values) {
    primeQualityPath(requestedQuality, inputScratch.getNumChannels(), values);
    transitionFrom = activeQuality;
    transitionTo = requestedQuality;
    transitionPosition = 0;
    crossfadingQuality = transitionFrom != transitionTo;
}

void YinYengAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    if (const auto state = parameters.copyState(); state.isValid())
        copyXmlToBinary(*state.createXml(), destinationData);
}

void YinYengAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (const auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr) {
        const auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid() && state.getType() == parameters.state.getType())
            parameters.replaceState(state);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new YinYengAudioProcessor();
}
