#include "PluginProcessor.h"

namespace {
float getParam(const juce::AudioProcessorValueTreeState& state, const char* id) {
    if (const auto* value = state.getRawParameterValue(id))
        return value->load();
    return 0.0f;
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
    result.push_back(std::make_unique<juce::AudioParameterChoice>("quality", "Quality", juce::StringArray { "Standard", "High" }, 0));
    result.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Bypass", false));
    return { result.begin(), result.end() };
}

void YinYengAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    dsp.prepare(sampleRate, static_cast<std::size_t>(juce::jmax(0, samplesPerBlock)));
}

void YinYengAudioProcessor::releaseResources() {
    dsp.reset();
}

bool YinYengAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& main = layouts.getMainOutputChannelSet();
    return (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo())
        && main == layouts.getMainInputChannelSet();
}

void YinYengAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    yinyeng::Parameters values;
    values.yin = getParam(parameters, "yin");
    values.yang = getParam(parameters, "yang");
    values.inputDb = getParam(parameters, "input");
    values.mix = getParam(parameters, "mix");
    values.outputDb = getParam(parameters, "output");
    values.autoGain = getParam(parameters, "autoGain") >= 0.5f;
    values.bypass = getParam(parameters, "bypass") >= 0.5f;
    dsp.setParameters(values);

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : left;
    dsp.processStereo(left, right, static_cast<std::size_t>(buffer.getNumSamples()));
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
