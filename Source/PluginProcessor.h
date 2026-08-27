#pragma once

#include <JuceHeader.h>

#include "DSP/YinYengDSP.h"

#include <array>

struct PluginTestAccess;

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
    friend struct PluginTestAccess;
    struct QualityPath {
        explicit QualityPath(std::size_t stages);

        void prepare(double sampleRate, int maxBlockSize, int channels);
        void reset();
        void process(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output,
                     int numSamples, int channels, const yinyeng::Parameters& values);

        std::size_t stages = 1;
        juce::dsp::Oversampling<float> oversampler;
        yinyeng::Processor dsp;
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> compensationDelay { 8192 };
        juce::AudioBuffer<float> scratch;
        int latencySamples = 0;
        int compensationSamples = 0;
    };

    void startQualityTransition(int requestedQuality);
    static int qualityIndex(float value) noexcept;
    yinyeng::Parameters currentParameters() const;

    QualityPath ecoPath { 1 };
    QualityPath normalPath { 2 };
    QualityPath highPath { 3 };
    std::array<QualityPath*, 3> qualityPaths { &ecoPath, &normalPath, &highPath };
    juce::AudioBuffer<float> inputScratch;
    juce::AudioBuffer<float> transitionScratch;
    juce::AudioBuffer<float> qualityWarmupScratch;
    int activeQuality = 1;
    int transitionFrom = 1;
    int transitionTo = 1;
    int transitionSamples = 1;
    int transitionPosition = 0;
    int pendingQuality = -1;
    bool crossfadingQuality = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessor)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
