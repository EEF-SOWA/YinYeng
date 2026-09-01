#pragma once

#include <JuceHeader.h>
#include "DSP/YinYengDSP.h"

class YinYengAudioProcessor final : public juce::AudioProcessor {
public:
    YinYengAudioProcessor();
    ~YinYengAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Yin & Yeng"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    using Oversampler = juce::dsp::Oversampling<float>;
    using DelayLine = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None>;

    void processOversamplingPath(juce::AudioBuffer<float>&, int factor);
    void resetOversamplingPath(int factor);

    yinyeng::Processor dsp2x;
    yinyeng::Processor dsp4x;
    std::unique_ptr<Oversampler> oversampler2x;
    std::unique_ptr<Oversampler> oversampler4x;
    DelayLine latencyCompensation2x { 512 };
    DelayLine latencyCompensation4x { 512 };
    juce::AudioBuffer<float> transitionBuffer;
    int activeOversampling = 2;
    int transitionTarget = 2;
    int preparedBlockSize = 0;
    int latency2x = 0;
    int latency4x = 0;
    float oversamplingBlend = 0.0f;
    float oversamplingBlendStep = 1.0f;
    bool oversamplingTransitionActive = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessor)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
