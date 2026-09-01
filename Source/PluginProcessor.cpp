#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace {
float getParam(const juce::AudioProcessorValueTreeState& state, const char* id) {
    if (const auto* value = state.getRawParameterValue(id)) return value->load();
    return 0.0f;
}
}

YinYengAudioProcessor::YinYengAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()) {}

juce::AudioProcessorValueTreeState::ParameterLayout YinYengAudioProcessor::createParameterLayout() {
    using P = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> result;
    result.push_back(std::make_unique<P>("inputTrim", "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<P>("yinEffect", "Yin Effect", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("yinCurve", "Yin Curve", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("yinAlgorithm", "Yin Algorithm", juce::StringArray{"Soft Saturation", "Cubic", "Sine Shape", "Chebyshev III"}, 0));
    result.push_back(std::make_unique<P>("yangDrive", "Yang Drive", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("yangMix", "Yang Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("yangAlgorithm", "Yang Algorithm", juce::StringArray{"Asymmetric Soft", "Even Fold", "Magnitude Crush", "Rectify"}, 0));
    result.push_back(std::make_unique<P>("tapeDrive", "Tape Drive", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    // Keep the stable parameter ID for existing sessions while presenting its
    // current role accurately to hosts and automation lanes.
    result.push_back(std::make_unique<P>("tapeBias", "Yang Asymmetry", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("tapeMix", "Tape Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("outputTrim", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<P>("dryWet", "Dry/Wet", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("oversampling", "Oversampling", juce::StringArray{"2x", "4x"}, 0));
    result.push_back(std::make_unique<juce::AudioParameterBool>("multiband", "Multiband", false));
    return { result.begin(), result.end() };
}

void YinYengAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const auto channels = static_cast<std::size_t>(std::max(1, getTotalNumInputChannels()));
    const auto maxBlock = static_cast<std::size_t>(std::max(8192, samplesPerBlock));
    oversampler2x = std::make_unique<Oversampler>(channels, 1,
        Oversampler::filterHalfBandPolyphaseIIR, true, true);
    oversampler4x = std::make_unique<Oversampler>(channels, 2,
        Oversampler::filterHalfBandPolyphaseIIR, true, true);
    oversampler2x->initProcessing(maxBlock);
    oversampler4x->initProcessing(maxBlock);
    oversampler2x->reset();
    oversampler4x->reset();

    dsp2x.prepare(sampleRate * 2.0, maxBlock * 2);
    dsp4x.prepare(sampleRate * 4.0, maxBlock * 4);

    latency2x = juce::roundToInt(oversampler2x->getLatencyInSamples());
    latency4x = juce::roundToInt(oversampler4x->getLatencyInSamples());
    const auto reportedLatency = std::max(latency2x, latency4x);
    setLatencySamples(reportedLatency);

    const juce::dsp::ProcessSpec delaySpec { sampleRate, static_cast<juce::uint32>(maxBlock),
                                            static_cast<juce::uint32>(channels) };
    latencyCompensation2x.prepare(delaySpec);
    latencyCompensation4x.prepare(delaySpec);
    latencyCompensation2x.setDelay(static_cast<float>(reportedLatency - latency2x));
    latencyCompensation4x.setDelay(static_cast<float>(reportedLatency - latency4x));
    latencyCompensation2x.reset();
    latencyCompensation4x.reset();
    transitionBuffer.setSize(static_cast<int>(channels), static_cast<int>(maxBlock),
                             false, true, false);
    preparedBlockSize = static_cast<int>(maxBlock);

    activeOversampling = getParam(parameters, "oversampling") > 0.5f ? 4 : 2;
    transitionTarget = activeOversampling;
    oversamplingBlend = activeOversampling == 4 ? 1.0f : 0.0f;
    oversamplingBlendStep = 1.0f / static_cast<float>(std::max(1.0, sampleRate * 0.015));
    oversamplingTransitionActive = false;
}

void YinYengAudioProcessor::releaseResources() {
    dsp2x.reset();
    dsp4x.reset();
    if (oversampler2x != nullptr) oversampler2x->reset();
    if (oversampler4x != nullptr) oversampler4x->reset();
    latencyCompensation2x.reset();
    latencyCompensation4x.reset();
    activeOversampling = 2;
    transitionTarget = 2;
    oversamplingBlend = 0.0f;
    oversamplingTransitionActive = false;
}

bool YinYengAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& main = layouts.getMainOutputChannelSet();
    return (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo())
        && main == layouts.getMainInputChannelSet();
}

void YinYengAudioProcessor::resetOversamplingPath(int factor) {
    if (factor == 4) {
        oversampler4x->reset();
        dsp4x.reset();
        latencyCompensation4x.reset();
    } else {
        oversampler2x->reset();
        dsp2x.reset();
        latencyCompensation2x.reset();
    }
}

void YinYengAudioProcessor::processOversamplingPath(juce::AudioBuffer<float>& buffer, int factor) {
    juce::dsp::AudioBlock<float> block(buffer);
    auto& oversampler = factor == 4 ? *oversampler4x : *oversampler2x;
    auto& activeDsp = factor == 4 ? dsp4x : dsp2x;
    auto oversampled = oversampler.processSamplesUp(block);
    auto* left = oversampled.getChannelPointer(0);
    auto* right = oversampled.getNumChannels() > 1 ? oversampled.getChannelPointer(1) : left;
    activeDsp.processStereo(left, right, oversampled.getNumSamples());
    oversampler.processSamplesDown(block);

    auto& delay = factor == 4 ? latencyCompensation4x : latencyCompensation2x;
    const auto compensation = std::max(latency2x, latency4x)
                            - (factor == 4 ? latency4x : latency2x);
    if (compensation <= 0)
        return;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
        auto* samples = buffer.getWritePointer(channel);
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
            delay.pushSample(channel, samples[sample]);
            samples[sample] = delay.popSample(channel);
        }
    }
}

void YinYengAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    if (preparedBlockSize > 0 && buffer.getNumSamples() > preparedBlockSize) {
        // A few hosts can exceed the block size supplied to prepareToPlay().
        // Split their buffer into preallocated-size views instead of allocating
        // or overrunning the oversampler/transition scratch buffers.
        auto* const* channelData = buffer.getArrayOfWritePointers();
        for (int offset = 0; offset < buffer.getNumSamples(); offset += preparedBlockSize) {
            const auto count = std::min(preparedBlockSize, buffer.getNumSamples() - offset);
            juce::AudioBuffer<float> chunk(channelData, buffer.getNumChannels(), offset, count);
            processBlock(chunk, midi);
        }
        return;
    }

    juce::ScopedNoDenormals noDenormals;
    yinyeng::Parameters p;
    p.inputTrimDb = getParam(parameters, "inputTrim");
    p.yinEffect = getParam(parameters, "yinEffect");
    p.yinCurve = getParam(parameters, "yinCurve");
    const auto yinAlgorithmIndex = juce::jlimit(0, 3, juce::roundToInt(getParam(parameters, "yinAlgorithm")));
    p.yinAlgorithm = static_cast<yinyeng::YinAlgorithm>(yinAlgorithmIndex);
    p.yangDrive = getParam(parameters, "yangDrive");
    p.yangMix = getParam(parameters, "yangMix");
    const auto algorithmIndex = juce::jlimit(0, 3, juce::roundToInt(getParam(parameters, "yangAlgorithm")));
    p.yangAlgorithm = static_cast<yinyeng::DistortionAlgorithm>(algorithmIndex);
    p.tapeDrive = getParam(parameters, "tapeDrive");
    p.tapeBias = getParam(parameters, "tapeBias");
    p.tapeMix = getParam(parameters, "tapeMix");
    p.outputTrimDb = getParam(parameters, "outputTrim");
    p.dryWet = getParam(parameters, "dryWet");
    p.multiband = getParam(parameters, "multiband") > 0.5f;
    dsp2x.setParameters(p);
    dsp4x.setParameters(p);

    const auto requestedOversampling = getParam(parameters, "oversampling") > 0.5f ? 4 : 2;
    if (oversampler2x == nullptr || oversampler4x == nullptr || buffer.getNumSamples() == 0)
        return;

    if (buffer.getNumChannels() > transitionBuffer.getNumChannels()) {
        jassertfalse;
        buffer.clear();
        return;
    }

    if (!oversamplingTransitionActive && requestedOversampling != activeOversampling) {
        transitionTarget = requestedOversampling;
        resetOversamplingPath(transitionTarget);
        oversamplingTransitionActive = true;
    } else if (oversamplingTransitionActive) {
        // A rapid UI change reverses the existing fade. Both paths are already
        // running, so this remains continuous without throwing either state away.
        transitionTarget = requestedOversampling;
    }

    if (!oversamplingTransitionActive) {
        processOversamplingPath(buffer, activeOversampling);
        return;
    }

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        transitionBuffer.copyFrom(channel, 0, buffer, channel, 0, buffer.getNumSamples());

    juce::AudioBuffer<float> fourXBuffer(transitionBuffer.getArrayOfWritePointers(),
                                         buffer.getNumChannels(), buffer.getNumSamples());
    processOversamplingPath(buffer, 2);
    processOversamplingPath(fourXBuffer, 4);

    const auto direction = transitionTarget == 4 ? 1.0f : -1.0f;
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
        oversamplingBlend = juce::jlimit(0.0f, 1.0f,
                                         oversamplingBlend + direction * oversamplingBlendStep);
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
            const auto twoX = buffer.getSample(channel, sample);
            const auto fourX = fourXBuffer.getSample(channel, sample);
            buffer.setSample(channel, sample,
                             twoX + oversamplingBlend * (fourX - twoX));
        }
    }

    const auto reachedTarget = transitionTarget == 4
        ? oversamplingBlend >= 1.0f
        : oversamplingBlend <= 0.0f;
    if (reachedTarget) {
        activeOversampling = transitionTarget;
        oversamplingTransitionActive = false;
    }
}

void YinYengAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = parameters.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void YinYengAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType())) parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new YinYengAudioProcessor(); }
