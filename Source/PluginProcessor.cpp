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
    result.push_back(std::make_unique<juce::AudioParameterChoice>("yinAlgorithm", "Yin Algorithm", juce::StringArray{"Soft Saturation", "Cubic", "Sine Shape"}, 0));
    result.push_back(std::make_unique<P>("yangDrive", "Yang Drive", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("yangMix", "Yang Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("yangAlgorithm", "Yang Algorithm", juce::StringArray{"Soft Clip", "Wave Fold", "Bit Crush", "Rectify"}, 0));
    result.push_back(std::make_unique<P>("tapeDrive", "Tape Drive", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("tapeBias", "Tape Bias", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("tapeMix", "Tape Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<P>("outputTrim", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<P>("dryWet", "Dry/Wet", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("oversampling", "Oversampling", juce::StringArray{"2x", "4x"}, 0));
    result.push_back(std::make_unique<juce::AudioParameterBool>("multiband", "Multiband", false));
    return { result.begin(), result.end() };
}

void YinYengAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    dsp.prepare(sampleRate, static_cast<std::size_t>(std::max(1, samplesPerBlock)));
}

void YinYengAudioProcessor::releaseResources() { dsp.reset(); }

bool YinYengAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& main = layouts.getMainOutputChannelSet();
    return (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo())
        && main == layouts.getMainInputChannelSet();
}

void YinYengAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    yinyeng::Parameters p;
    p.inputTrimDb = getParam(parameters, "inputTrim");
    p.yinEffect = getParam(parameters, "yinEffect");
    p.yinCurve = getParam(parameters, "yinCurve");
    const auto yinAlgorithmIndex = juce::jlimit(0, 2, juce::roundToInt(getParam(parameters, "yinAlgorithm") * 2.0f));
    p.yinAlgorithm = static_cast<yinyeng::YinAlgorithm>(yinAlgorithmIndex);
    p.yangDrive = getParam(parameters, "yangDrive");
    p.yangMix = getParam(parameters, "yangMix");
    const auto algorithmIndex = juce::jlimit(0, 3, juce::roundToInt(getParam(parameters, "yangAlgorithm") * 3.0f));
    p.yangAlgorithm = static_cast<yinyeng::DistortionAlgorithm>(algorithmIndex);
    p.tapeDrive = getParam(parameters, "tapeDrive");
    p.tapeBias = getParam(parameters, "tapeBias");
    p.tapeMix = getParam(parameters, "tapeMix");
    p.outputTrimDb = getParam(parameters, "outputTrim");
    p.dryWet = getParam(parameters, "dryWet");
    p.oversampling = getParam(parameters, "oversampling") > 0.5f ? 4 : 2;
    p.multiband = getParam(parameters, "multiband") > 0.5f;
    dsp.setParameters(p);

    if (buffer.getNumChannels() == 1) {
        dsp.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(0), static_cast<std::size_t>(buffer.getNumSamples()));
    } else {
        dsp.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), static_cast<std::size_t>(buffer.getNumSamples()));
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
