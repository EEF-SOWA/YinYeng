#pragma once

#include <JuceHeader.h>

#include "DSP/YinYengDSP.h"
#include "Presets/FactoryPresets.h"
#include "Dsp/Oversampling.h"

#include <array>
#include <atomic>
#include <utility>

struct PluginTestAccess;

// Host-facing bool parameters snap any incoming normalised value to 0/1 at
// setValue() time. Some hosts and fuzzers deliver fractional values (e.g. the
// parameter fuzzer in pluginval); AudioParameterBool stores such values
// verbatim and APVTS re-flushes the remnant into the state tree during
// restoration, so generic round-trip checks read back a non-binary value.
// This parameter keeps AudioParameterBool's host contract (2 steps, discrete +
// boolean flags, On/Off text) while snapping every write. It derives from
// RangedAudioParameter directly because AudioParameterBool::setValue and its
// value member are private in JUCE 8.
class SnappedAudioParameterBool final : public juce::RangedAudioParameter {
public:
    SnappedAudioParameterBool(const juce::ParameterID& id, const juce::String& name, bool default_)
        : juce::RangedAudioParameter(id, name),
          defaultValue(default_ ? 1.0f : 0.0f),
          value(default_ ? 1.0f : 0.0f) {}

    const juce::NormalisableRange<float>& getNormalisableRange() const override { return binaryRange; }

    float getValue() const override { return value.load(std::memory_order_relaxed); }

    void setValue(float newValue) override
    {
        const auto snapped = newValue >= 0.5f ? 1.0f : 0.0f;
        value.store(snapped, std::memory_order_relaxed);
    }

    float getDefaultValue() const override { return defaultValue; }
    int getNumSteps() const override { return 2; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return true; }

    juce::String getText(float normalisedValue, int maximumStringLength) const override
    {
        auto text = normalisedValue >= 0.5f ? juce::String("On") : juce::String("Off");
        return maximumStringLength > 0 ? text.substring(0, maximumStringLength) : text;
    }

    float getValueForText(const juce::String& text) const override
    {
        const auto lowered = text.toLowerCase();
        if (lowered == "on" || lowered == "yes" || lowered == "true")
            return 1.0f;
        if (lowered == "off" || lowered == "no" || lowered == "false")
            return 0.0f;
        return lowered.getIntValue() != 0 ? 1.0f : 0.0f;
    }

private:
    const juce::NormalisableRange<float> binaryRange { 0.0f, 1.0f, 1.0f };
    const float defaultValue;
    std::atomic<float> value;
};

class YinYengAudioProcessor final : public juce::AudioProcessor {
public:
    YinYengAudioProcessor();
    ~YinYengAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Yin & Yeng"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // The wet path carries recursive state that keeps emitting after the
    // input goes silent: the flux DC blocker is the slowest (120 ms), so a
    // five-time-constant tail of ~0.6 s covers the residual decay.
    double getTailLengthSeconds() const override { return 0.6; }
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram.load(std::memory_order_relaxed); }
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    float getInputPeak() const noexcept { return inputPeak.load(std::memory_order_relaxed); }
    float getOutputPeak() const noexcept { return outputPeak.load(std::memory_order_relaxed); }
    float getAutoGainCompensationDb() const noexcept { return autoGainCompensationDb.load(std::memory_order_relaxed); }
    void saveUserPreset(const juce::String& name);
    bool loadUserPreset(const juce::String& name);
    juce::StringArray listUserPresets() const;

    // Effective oversampling stage count a nominal tier actually runs at a
    // given host rate. prepare() drops one stage per host-rate doubling above
    // 48 kHz, clamped to >= 1, so at 384 kHz (three doublings) every tier
    // collapses onto a single stage and Normal and High render bit-identical
    // output. The editor uses this to avoid promising a difference that does
    // not exist. Single source of truth - QualityPath::prepare calls it too.
    static int activeOversamplingStages(int nominalStages, double sampleRate) noexcept;

private:
    friend struct PluginTestAccess;
    struct QualityPath {
        explicit QualityPath(std::size_t stages, bool useEcoStage0 = false);

        void prepare(double sampleRate, int maxBlockSize, int channels);
        void reset();
        void process(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output,
                     int numSamples, int channels, const yinyeng::Parameters& values);

        std::size_t stages = 1;
        bool useEcoStage0 = false;
        // Effective stage count after sample-rate adaptation. prepare() drops
        // one stage per doubling of the host rate above 48 kHz so the internal
        // DSP rate (and its harmonic behaviour) stays near the 48 kHz tuning.
        std::size_t activeStages = 1;
        // eon::Oversampler (pinned eon-platform) replaces the JUCE oversampler:
        // same polyphase half-band core in plugin and headless renderer, and a
        // deeper stage-0 stopband (-113 dB Kaiser) than the JUCE equiripple set.
        eon::Oversampler osL, osR;
        juce::AudioBuffer<float> upL, upR;
        yinyeng::Processor dsp;
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> compensationDelay { 8192 };
        juce::AudioBuffer<float> scratch;
        int latencySamples = 0;
        int compensationSamples = 0;
        std::size_t processCalls = 0;
    };

    void processChunk(juce::AudioBuffer<float>& buffer, int bufferOffset, int numSamples,
                      int channels, const yinyeng::Parameters& values);
    void startQualityTransition(int requestedQuality, const yinyeng::Parameters& values);
    void primeQualityPath(int quality, int channels, const yinyeng::Parameters& values);
    void beginPriming(int channels);
    void continuePriming(const yinyeng::Parameters& values);
    void cancelPriming() noexcept;
    void appendInputHistory(int numSamples, int channels);
    void updateMeters(const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output,
                      int numSamples, int channels) noexcept;
    void applyPreset(const yinyeng::presets::FactoryPreset& preset);
    void setParameterValue(const juce::String& id, float value);
    juce::ValueTree validatedState(const juce::ValueTree& state) const;
    static int qualityIndex(float value) noexcept;
    static std::pair<float, float> equalGainCrossfade(float fraction) noexcept;
    yinyeng::Parameters currentParameters() const;

    // Eco now uses 4x internal processing with the cheaper stage-0 bank.
    // This removes the dominant 2x nonlinear fold while retaining a CPU tier
    // below Normal's full stage-0 filter.
    QualityPath ecoPath { 2, true };
    QualityPath normalPath { 2, false };
    // High runs 16x so its internal rate stays near 768 kHz at every host
    // rate; that is what puts the yin-hot fold floor inside the audible band
    // under the -60 dB T3 bar where 4x and 8x miss it.
    QualityPath highPath { 4 };
    std::array<QualityPath*, 3> qualityPaths { &ecoPath, &normalPath, &highPath };
    juce::AudioBuffer<float> inputScratch;
    juce::AudioBuffer<float> outputScratch;
    juce::AudioBuffer<float> transitionScratch;
    juce::AudioBuffer<float> qualityWarmupScratch;
    juce::AudioBuffer<float> inputHistory;
    juce::AudioBuffer<float> primingScratch;
    juce::AudioBuffer<float> bypassScratch;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> bypassDelay { 8192 };
    int inputHistoryCapacity = 0;
    int inputHistoryWritePosition = 0;
    int inputHistorySize = 0;
    int primingReadPosition = 0;
    int primingRemaining = 0;
    int primingChannels = 0;
    int primingBlocksPerCallback = 1;
    // The incoming tier is replayed with recent programme before the fade
    // starts, so its delay lines and followers do not still hold pre-switch
    // audio when it reaches the output. The window length was measured on
    // 2026-10-27 against the steady tier-switch error: 0.12 s, 0.25 s, 0.5 s
    // and 1.0 s all produced the same +-0.19 dB level trajectory, and the
    // shorter window actually shortened the macro-on artefact tail
    // (17 ms above -20 dB at 0.12 s against 46 ms at 1.0 s). 0.25 s keeps a
    // 2x margin over the shortest window that measured clean while keeping the
    // whole transition inside the documented 16-block budget, instead of the
    // 30 blocks a 1 s window costs. Evidence:
    // docs/sound-quality-review/2026-10-27-transition-and-ceiling.
    static constexpr double primingWindowSeconds = 0.25;
    int activeQuality = 2;
    int transitionFrom = 2;
    int transitionTo = 2;
    int transitionSamples = 1;
    int transitionPosition = 0;
    int pendingQuality = -1;
    bool crossfadingQuality = false;
    std::atomic<int> currentProgram { 0 };
    float bypassDryMix = 0.0f;
    float bypassMixStep = 1.0f;
    float meterDecay = 0.0f;
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> autoGainCompensationDb { 0.0f };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessor)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
