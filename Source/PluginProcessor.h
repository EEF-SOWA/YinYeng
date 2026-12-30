#pragma once

#include <JuceHeader.h>

#include "DSP/StereoOversampler.h"
#include "DSP/YinYengDSP.h"
#include "ParameterIds.h"
#include "Presets/FactoryPresets.h"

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

class YinYengAudioProcessor final : public juce::AudioProcessor,
                                     private juce::Timer {
public:
    YinYengAudioProcessor();
    ~YinYengAudioProcessor() override;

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
    // The YANG coupling capacitor decays last (~2.3 s time constant): measured worst case to -100 dBFS is 9.17 s.
    // shortcut: assumes Output at 0 dB (+24 dB adds about 6 s), scale with the trim if a host's cut is ever audible.
    double getTailLengthSeconds() const override { return 9.5; }
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram.load(std::memory_order_relaxed); }
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    static constexpr int kMinEditorWidth = 820;
    static constexpr int kMinEditorHeight = 560;
    static constexpr int kMaxEditorWidth = 1180;
    static constexpr int kMaxEditorHeight = 760;

    // Declared before APVTS so parameters release their UndoManager listener before it dies.
    mutable juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState parameters;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    struct ParameterSnapshot {
        std::array<float, yinyeng::params::kAll.size()> values {};
        bool valid = false;
    };
    struct PresetSelection {
        bool factoryApplied = false;
        int factoryProgram = 0;
        juce::String userPresetName;
    };

    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    bool canUndo() const noexcept;
    bool canRedo() const noexcept;
    void performUndo();
    void performRedo();
    void beginUndoGesture(juce::StringRef parameterId);
    void endUndoGesture();
    bool isSlotBActive() const noexcept { return activeABSlot.load(std::memory_order_relaxed) == 1; }
    void toggleABSlot();
    void copyActiveSlotToOther();
    juce::Point<int> getSavedEditorSize() const noexcept;
    void setSavedEditorSize(int width, int height) noexcept;
    void resetParametersToDefault();
    static juce::File defaultUserPresetDirectory();
    void setUserPresetDirectory(juce::File directory);
    float getInputPeak() const noexcept { return inputPeak.load(std::memory_order_relaxed); }
    float getOutputPeak() const noexcept { return outputPeak.load(std::memory_order_relaxed); }
    float getAutoGainCompensationDb() const noexcept { return autoGainCompensationDb.load(std::memory_order_relaxed); }
    std::uint32_t getFactoryPresetGeneration() const noexcept { return factoryPresetGeneration.load(std::memory_order_acquire); }
    // False until a factory preset is actually applied; the browser then shows no factory entry.
    bool isFactoryPresetApplied() const noexcept { return factoryPresetApplied.load(std::memory_order_relaxed); }
    // Bumped whenever the user preset list may have changed (save, delete, state restore).
    std::uint32_t getUserPresetListGeneration() const noexcept { return userPresetListGeneration.load(std::memory_order_relaxed); }
    juce::String getSelectedUserPresetName() const;
    void clearSelectedUserPreset(juce::StringRef name);
    bool saveUserPreset(const juce::String& name, bool selectInPresetBrowser = false);
    bool loadUserPreset(const juce::String& name);
    bool deleteUserPreset(const juce::String& name);
    juce::StringArray listUserPresets() const;

private:
    friend struct PluginTestAccess;
    // Whole-sample delay: JUCE's DelayLine pays a modulo per push and per pop.
    struct IntegerDelay {
        void prepare(int channels, int delaySamples);
        void reset() noexcept;
        void processBlock(int channel, const float* input, float* output, int numSamples) noexcept;
        void pushBlock(int channel, const float* input, int numSamples) noexcept;
        float process(int channel, float sample) noexcept {
            if (delay == 0)
                return sample;
            auto& position = positions[static_cast<std::size_t>(channel)];
            auto* data = ring.getWritePointer(channel);
            const auto delayed = data[position];
            data[position] = sample;
            position = position + 1 == delay ? 0 : position + 1;
            return delayed;
        }

        juce::AudioBuffer<float> ring;
        std::array<int, 2> positions {};
        int delay = 0;
    };
    // Transient scratch buffers shared across all quality paths (only one runs at a time).
    struct SharedPathScratch {
        juce::AudioBuffer<float> upL;
        juce::AudioBuffer<float> upR;
        juce::AudioBuffer<float> tmp2x;
        juce::AudioBuffer<float> tmp4x;
        juce::AudioBuffer<float> downScratch;
        yinyeng::OversamplerScratch osScratch {};

        void prepare(int maxChunkSize, int maxFactor, int channels);
    };
    struct QualityPath {
        QualityPath(std::size_t stages, yinyeng::StereoOversamplerBase& oversampler,
                    SharedPathScratch& sharedScratch);

        void prepare(double sampleRate, int maxChunkSize, int channels);
        void reset();
        void process(const juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& output,
                     int numSamples, int channels, const yinyeng::Parameters& values);

        std::size_t stages = 1;
        // Effective stage count after sample-rate adaptation. prepare() drops
        // one stage per doubling of the host rate above 48 kHz so the internal
        // DSP rate (and its harmonic behaviour) stays near the 48 kHz tuning.
        std::size_t activeStages = 1;
        yinyeng::StereoOversamplerBase& oversampler;
        SharedPathScratch& shared;
        yinyeng::Processor dsp;
        IntegerDelay compensationDelay;
        int latencySamples = 0;
        int fractionDelay = 0; // oversampled samples that make the round trip whole
        std::array<std::array<float, 8>, 2> fractionHistory {};
        int compensationSamples = 0;
        std::size_t processCalls = 0;
        // Consecutive samples of exact-zero input with output below -100 dBFS;
        // past silenceTailSamples the DSP is skipped because its tail is gone.
        std::size_t silentInputSamples = 0;
        std::size_t silenceTailSamples = 0;
    };

    void processChunk(juce::AudioBuffer<float>& buffer, int bufferOffset, int numSamples,
                      int channels, const yinyeng::Parameters& values);
    void startQualityTransition(int requestedQuality, int channels, const yinyeng::Parameters& values);
    void primeQualityPath(int quality, int channels, const yinyeng::Parameters& values);
    void appendInputHistory(int numSamples, int channels);
    void updateMeters(const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output,
                      int numSamples, int channels) noexcept;
    void applyPreset(const yinyeng::presets::FactoryPreset& preset, int index);
    void setParameterValue(juce::StringRef id, float value);
    void applySnapshot(const ParameterSnapshot& snapshot, int slot);
    PresetSelection capturePresetSelection() const;
    void applyPresetSelection(const PresetSelection& selection);
    void applyOrRecordSnapshot(const ParameterSnapshot& after, int afterSlot, const PresetSelection& afterSelection);
    void flushPendingUndoClear() const;
    // Polls pendingPresetGeneration so the audio thread never posts to the message queue.
    void timerCallback() override;
    void flushPendingPresetNotifications();
    juce::ValueTree validatedState(const juce::ValueTree& state) const;
    static int qualityIndex(float value) noexcept;
    static std::pair<float, float> crossfadeGains(float fraction) noexcept;
    yinyeng::Parameters currentParameters() const;

    ParameterSnapshot captureParameterSnapshot() const;

    // Cached parameter pointers avoid APVTS string-hash lookups on every processBlock.
    juce::RangedAudioParameter* yinParam = nullptr;
    juce::RangedAudioParameter* yangParam = nullptr;
    juce::RangedAudioParameter* inputParam = nullptr;
    juce::RangedAudioParameter* mixParam = nullptr;
    juce::RangedAudioParameter* outputParam = nullptr;
    juce::RangedAudioParameter* autoGainParam = nullptr;
    juce::RangedAudioParameter* qualityParam = nullptr;
    juce::RangedAudioParameter* analogFinishParam = nullptr;
    juce::RangedAudioParameter* bypassParam = nullptr;
    juce::RangedAudioParameter* linkParam = nullptr;
    juce::RangedAudioParameter* punishParam = nullptr;

    SharedPathScratch sharedPathScratch;
    yinyeng::StereoOversampler<1> ecoOversampler;
    yinyeng::StereoOversampler<2> normalOversampler;
    yinyeng::StereoOversampler<3> highOversampler;
    QualityPath ecoPath { 1, ecoOversampler, sharedPathScratch };
    QualityPath normalPath { 2, normalOversampler, sharedPathScratch };
    QualityPath highPath { 3, highOversampler, sharedPathScratch };
    std::array<QualityPath*, 3> qualityPaths { &ecoPath, &normalPath, &highPath };
    juce::AudioBuffer<float> inputScratch;
    juce::AudioBuffer<float> outputScratch;
    juce::AudioBuffer<float> transitionScratch;
    juce::AudioBuffer<float> inputHistory;
    juce::AudioBuffer<float> primingScratch;
    IntegerDelay bypassDelay;
    int inputHistoryCapacity = 0;
    int inputHistoryWritePosition = 0;
    int inputHistorySize = 0;
    int activeQuality = 1;
    int transitionFrom = 1;
    int transitionTo = 1;
    int transitionSamples = 1;
    int transitionPosition = 0;
    int pendingQuality = -1;
    bool crossfadingQuality = false;
    bool wetSuspendedByBypass = false;
    std::atomic<int> currentProgram { 0 };
    std::atomic<std::uint64_t> pendingPresetGeneration { 0 };
    std::uint64_t syncedPresetGeneration = 0; // message thread only
    std::atomic<std::uint64_t> pendingUndoClearGeneration { 0 };
    mutable std::uint64_t syncedUndoClearGeneration = 0; // message thread only
    mutable juce::String pendingUndoParameterId;
    float pendingUndoValue = 0.0f;
    mutable bool undoGestureActive = false;
    float bypassDryMix = 0.0f;
    float bypassMixStep = 1.0f;
    float meterDecay = 0.0f;
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> autoGainCompensationDb { 0.0f };
    std::atomic<bool> factoryPresetApplied { false };
    std::atomic<std::uint32_t> factoryPresetGeneration { 0 };
    std::atomic<std::uint32_t> userPresetListGeneration { 0 };
    std::atomic<int> activeABSlot { 0 };
    std::atomic<int> savedEditorWidth { kMinEditorWidth };
    std::atomic<int> savedEditorHeight { kMinEditorHeight };
    std::array<ParameterSnapshot, 2> abSnapshots {};
    juce::String selectedUserPresetName;
    juce::File userPresetDirectory { defaultUserPresetDirectory() };
    // Guards PRESETS, abSnapshots and userPresetDirectory; take before APVTS locks, never on the audio thread.
    mutable juce::CriticalSection presetStateLock;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessor)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
