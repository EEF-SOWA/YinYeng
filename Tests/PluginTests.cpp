#include <juce_audio_processors/juce_audio_processors.h>

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Presets/FactoryPresets.h"
#include "support/AllocationGuard.h"
#include "support/Require.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

struct EditorTestAccess {
    static void tick(YinYengAudioProcessorEditor& editor) { editor.timerCallback(); }
    static bool isPresetModified(const YinYengAudioProcessorEditor& editor) {
        return editor.presetBrowserController.isModified();
    }
};

struct PluginTestAccess {
    static juce::ValueTree validatedState(const YinYengAudioProcessor& processor, const juce::ValueTree& state) {
        return processor.validatedState(state);
    }
    static yinyeng::Parameters currentParameters(const YinYengAudioProcessor& processor) {
        return processor.currentParameters();
    }
    static void flushAsyncHostSync(YinYengAudioProcessor& processor) {
        processor.flushPendingPresetNotifications();
    }
    static int activeQuality(const YinYengAudioProcessor& processor) { return processor.activeQuality; }
    static std::uint64_t pendingPresetGeneration(const YinYengAudioProcessor& processor) {
        return processor.pendingPresetGeneration.load(std::memory_order_acquire);
    }
    static std::uint64_t syncedPresetGeneration(const YinYengAudioProcessor& processor) {
        return processor.syncedPresetGeneration;
    }
    static int pendingQuality(const YinYengAudioProcessor& processor) { return processor.pendingQuality; }
    static bool isCrossfading(const YinYengAudioProcessor& processor) { return processor.crossfadingQuality; }
    static int transitionFrom(const YinYengAudioProcessor& processor) { return processor.transitionFrom; }
    static int transitionTo(const YinYengAudioProcessor& processor) { return processor.transitionTo; }
    static int transitionPosition(const YinYengAudioProcessor& processor) { return processor.transitionPosition; }
    static int inputHistoryWritePosition(const YinYengAudioProcessor& processor) {
        return processor.inputHistoryWritePosition;
    }
    static int inputHistorySize(const YinYengAudioProcessor& processor) { return processor.inputHistorySize; }
    static float bypassDryMix(const YinYengAudioProcessor& processor) { return processor.bypassDryMix; }
    static std::size_t processCalls(const YinYengAudioProcessor& processor, int quality) {
        return processor.qualityPaths[static_cast<std::size_t>(quality)]->processCalls;
    }
    static float pathOutputDb(const YinYengAudioProcessor& processor, int quality) {
        return processor.qualityPaths[static_cast<std::size_t>(quality)]->dsp.getParameters().outputDb;
    }
    static bool isSkippingSilence(const YinYengAudioProcessor& processor, int quality) {
        const auto& path = *processor.qualityPaths[static_cast<std::size_t>(quality)];
        return path.silentInputSamples > path.silenceTailSamples;
    }
    static std::pair<float, float> crossfadeGains(float fraction) {
        return YinYengAudioProcessor::crossfadeGains(fraction);
    }
    static float renderQualityPathSilence(YinYengAudioProcessor& processor, int quality, int numSamples) {
        constexpr int blockSize = 128;
        juce::AudioBuffer<float> input(2, blockSize);
        juce::AudioBuffer<float> output(2, blockSize);
        auto values = processor.currentParameters();
        values.bypass = false;
        float peak = 0.0f;
        for (int rendered = 0; rendered < numSamples; rendered += blockSize) {
            const auto samples = juce::jmin(blockSize, numSamples - rendered);
            input.clear();
            output.clear();
            processor.qualityPaths[static_cast<std::size_t>(quality)]->process(
                input, output, samples, 2, values);
            for (int channel = 0; channel < 2; ++channel)
                for (int sample = 0; sample < samples; ++sample)
                    peak = juce::jmax(peak, std::abs(output.getSample(channel, sample)));
        }
        return peak;
    }
};

namespace {
void testExactPublicHostParameterIds() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    const std::vector<juce::String> expected {
        "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link", "punish"
    };
    const auto& actual = processor->getParameters();

    require(static_cast<std::size_t>(actual.size()) == expected.size(), "host parameter count changed");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(actual[index]);
        require(ranged != nullptr, "host parameter is not ranged");
        require(ranged->getParameterID() == expected[index], "host parameter ID or order changed");
    }
}

void testNativeHostBypassUsesPublicBypassParameter() {
    YinYengAudioProcessor processor;
    require(processor.getBypassParameter() == processor.parameters.getParameter("bypass"),
            "native host bypass is not backed by the public bypass parameter");
}

juce::RangedAudioParameter& parameterWithId(juce::AudioProcessor& processor, const juce::String& id) {
    for (auto* parameter : processor.getParameters()) {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            ranged != nullptr && ranged->getParameterID() == id) {
            return *ranged;
        }
    }

    std::cerr << "FAIL: missing host parameter " << id << '\n';
    std::exit(EXIT_FAILURE);
}

void setParameter(juce::AudioProcessor& processor, const juce::String& id, float value);
std::unique_ptr<juce::AudioProcessor> makePreparedQualityProcessor(int quality, double sampleRate = 48000.0);

void testForeignStateIsRejected() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto& yin = parameterWithId(*processor, "yin");
    yin.setValueNotifyingHost(yin.convertTo0to1(0.75f));
    const auto expectedYin = yin.convertFrom0to1(yin.getValue());

    juce::XmlElement foreignState("FOREIGN_PARAMETERS");
    juce::MemoryBlock foreignData;
    juce::AudioPluginInstance::copyXmlToBinary(foreignState, foreignData);
    processor->setStateInformation(foreignData.getData(), static_cast<int>(foreignData.getSize()));

    juce::MemoryBlock restoredData;
    processor->getStateInformation(restoredData);
    const auto restoredState = juce::AudioPluginInstance::getXmlFromBinary(
        restoredData.getData(), static_cast<int>(restoredData.getSize()));

    require(restoredState != nullptr, "state restore produced no XML");
    require(restoredState->hasTagName("PARAMETERS"), "foreign state root replaced APVTS state");
    require(yin.convertFrom0to1(yin.getValue()) == expectedYin, "foreign state changed current parameter");
}

void testFactoryProgramApi() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    const auto factoryPresets = yinyeng::presets::all();
    require(processor->getNumPrograms() == static_cast<int>(factoryPresets.size()),
            "factory program count does not match the preset bank");
    for (int index = 0; index < processor->getNumPrograms(); ++index) {
        require(processor->getProgramName(index) == factoryPresets[static_cast<std::size_t>(index)].name,
                "factory program name does not match the preset bank");
    }

    processor->setCurrentProgram(3);
    require(std::abs(parameterWithId(*processor, "yin").convertFrom0to1(
                         parameterWithId(*processor, "yin").getValue()) - factoryPresets[3].yin) < 1.0e-6f,
            "factory program did not apply its Yin value");
}

void testNonMessageThreadProgramChangeUpdatesDspAndDefersHostSync() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    const auto factoryPresets = yinyeng::presets::all();
    YinYengAudioProcessor processor;
    std::thread audioThread([&processor] {
        processor.setCurrentProgram(5);
    });
    audioThread.join();
    const auto immediate = PluginTestAccess::currentParameters(processor);
    require(std::abs(immediate.yin - factoryPresets[5].yin) < 1.0e-6f,
            "non-message-thread program change did not update DSP parameters immediately");
    require(PluginTestAccess::pendingPresetGeneration(processor) >
                PluginTestAccess::syncedPresetGeneration(processor),
            "off-message-thread program change did not queue a deferred host sync");
    PluginTestAccess::flushAsyncHostSync(processor);
    for (const auto* id : yinyeng::params::kAll) {
        const auto* raw = processor.parameters.getRawParameterValue(id);
        auto& param = parameterWithId(processor, id);
        require(raw != nullptr && std::abs(raw->load() - param.convertFrom0to1(param.getValue())) < 1.0e-6f,
                (std::string("deferred host/APVTS sync did not update raw value for ") + id).c_str());
    }
}

// Regression: getStateInformation() used to flush the deferred APVTS cache only
// on the message thread. A host serialising from a background thread right
// after an audio-thread program change saved the stale, pre-preset values.
void testStateSaveFromNonMessageThreadCapturesDeferredPresetValues() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    std::thread audioThread([&processor] {
        processor.setCurrentProgram(5);
    });
    audioThread.join();

    juce::MemoryBlock stateData;
    std::thread backgroundThread([&] { processor.getStateInformation(stateData); });
    backgroundThread.join(); // a host autosave thread is not the JUCE message thread
    const auto xml = juce::AudioPluginInstance::getXmlFromBinary(stateData.getData(),
                                                                 static_cast<int>(stateData.getSize()));
    require(xml != nullptr, "state save after deferred program change produced no XML");
    for (const auto* id : yinyeng::params::kAll) {
        const auto* paramChild = xml->getChildByName("PARAM");
        auto& expected = parameterWithId(processor, id);
        const auto expectedValue = expected.convertFrom0to1(expected.getValue());
        bool found = false;
        for (auto* child = paramChild; child != nullptr; child = child->getNextElementWithTagName("PARAM")) {
            if (child->getStringAttribute("id") == id) {
                require(std::abs(static_cast<float>(child->getDoubleAttribute("value")) - expectedValue) < 1.0e-5f,
                        (std::string("saved state has stale value for ") + id).c_str());
                found = true;
                break;
            }
        }
        require(found, (std::string("saved state has no PARAM entry for ") + id).c_str());
    }
}

// An audio-thread program change must not allocate; hosts deliver VST3 program changes on it.
std::size_t audioThreadProgramChangeAllocations() {
    YinYengAudioProcessor processor;
    std::size_t allocations = 0;
    std::thread audioThread([&processor, &allocations] {
        yinyeng::test::AllocationScope scope;
        processor.setCurrentProgram(5);
        allocations = scope.allocationsSoFar();
    });
    audioThread.join();
    return allocations;
}

void testAudioThreadProgramChangeDoesNotAllocate() {
    require(audioThreadProgramChangeAllocations() == 0, "program change allocated without a message manager");
    juce::ScopedJuceInitialiser_GUI initialiseGui; // the deferred-sync branch needs a message manager
    require(audioThreadProgramChangeAllocations() == 0, "audio-thread program change allocated on the deferred path");
}

// Bypass is a host transport-style switch, not part of a preset's sound.
void testUserPresetRecallDoesNotRestoreBypass() {
    YinYengAudioProcessor processor;
    setParameter(processor, "bypass", 1.0f);
    processor.saveUserPreset("Bypassed");
    setParameter(processor, "bypass", 0.0f);
    require(processor.loadUserPreset("Bypassed"), "bypassed user preset did not load");
    require(parameterWithId(processor, "bypass").getValue() < 0.5f, "user preset recall restored bypass");
    setParameter(processor, "bypass", 1.0f);
    processor.setCurrentProgram(1);
    require(parameterWithId(processor, "bypass").getValue() >= 0.5f, "factory preset recall cleared bypass");
}

void testFactoryPresetAppliedFlagFollowsRecallAndState() {
    const auto roundTrip = [](YinYengAudioProcessor& from, YinYengAudioProcessor& to) {
        juce::MemoryBlock stateData;
        from.getStateInformation(stateData);
        to.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    };
    YinYengAudioProcessor source;
    require(!source.isFactoryPresetApplied(), "fresh processor reports a factory preset");
    YinYengAudioProcessor fresh;
    roundTrip(source, fresh);
    require(!fresh.isFactoryPresetApplied(), "restored fresh state reports a factory preset");

    source.setCurrentProgram(3);
    require(source.isFactoryPresetApplied(), "factory recall did not set the applied flag");
    YinYengAudioProcessor restored;
    roundTrip(source, restored);
    require(restored.isFactoryPresetApplied() && restored.getCurrentProgram() == 3,
            "applied flag or program lost in state round trip");

    source.saveUserPreset("Mine");
    require(source.loadUserPreset("Mine"), "user preset did not load");
    require(!source.isFactoryPresetApplied(), "user preset recall left the factory flag set");
}

void testUserPresetListGenerationBumpsOnSaveAndRestore() {
    YinYengAudioProcessor processor;
    const auto initial = processor.getUserPresetListGeneration();
    processor.saveUserPreset("Gen");
    const auto afterSave = processor.getUserPresetListGeneration();
    require(afterSave != initial, "saveUserPreset did not bump the list generation");
    juce::MemoryBlock stateData;
    processor.getStateInformation(stateData);
    processor.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    require(processor.getUserPresetListGeneration() != afterSave, "state restore did not bump the list generation");
}

void testStateRoundTripPreservesAllPublicParametersAndPresetTree() {
    std::unique_ptr<juce::AudioProcessor> source(createPluginFilter());
    source->setCurrentProgram(7);
    setParameter(*source, "yin", 0.713f);
    setParameter(*source, "yang", 0.286f);
    setParameter(*source, "input", -4.37f);
    setParameter(*source, "mix", 0.642f);
    setParameter(*source, "output", 1.91f);
    setParameter(*source, "autoGain", 0.0f);
    setParameter(*source, "quality", 2.0f);
    setParameter(*source, "analogFinish", 1.0f);
    setParameter(*source, "bypass", 1.0f);
    setParameter(*source, "punish", 1.0f);

    juce::MemoryBlock stateData;
    source->getStateInformation(stateData);
    const auto xml = juce::AudioPluginInstance::getXmlFromBinary(stateData.getData(), stateData.getSize());
    require(xml != nullptr && xml->getChildByName("PRESETS") != nullptr,
            "serialized state does not retain the user preset tree");

    std::unique_ptr<juce::AudioProcessor> restored(createPluginFilter());
    restored->setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link", "punish" }) {
        const auto& expected = parameterWithId(*source, id);
        const auto& actual = parameterWithId(*restored, id);
        require(std::abs(expected.getValue() - actual.getValue()) < 1.0e-6f,
                "state round trip changed a public parameter");
    }
    require(restored->getCurrentProgram() == 7, "state round trip changed selected factory preset");
}

void testMetersExposeFiniteSnapshots() {
    auto processor = makePreparedQualityProcessor(1);
    juce::AudioBuffer<float> block(2, 128);
    for (int sample = 0; sample < block.getNumSamples(); ++sample) {
        const auto value = 0.25f * std::sin(2.0f * static_cast<float>(M_PI) * 440.0f
                                            * static_cast<float>(sample) / 48000.0f);
        block.setSample(0, sample, value);
        block.setSample(1, sample, value);
    }
    juce::MidiBuffer midi;
    processor->processBlock(block, midi);
    const auto& concrete = dynamic_cast<const YinYengAudioProcessor&>(*processor);
    require(std::isfinite(concrete.getInputPeak()) && concrete.getInputPeak() > 0.0f,
            "input meter did not receive audio-thread peak data");
    require(std::isfinite(concrete.getOutputPeak()) && concrete.getOutputPeak() > 0.0f,
            "output meter did not receive audio-thread peak data");
    require(std::isfinite(concrete.getAutoGainCompensationDb()),
            "Auto Gain meter did not expose a finite compensation value");
}

void testBypassIsLatencyAlignedAndSoft() {
    auto processor = makePreparedQualityProcessor(2);
    setParameter(*processor, "yin", 0.82f);
    setParameter(*processor, "yang", 0.63f);
    const auto latency = processor->getLatencySamples();
    require(latency > 0, "bypass test requires a reported processing latency");

    constexpr int blockSize = 128;
    constexpr int blocks = 72;
    constexpr int bypassOnBlock = 10;
    constexpr int bypassOffBlock = 40;
    constexpr float toneAmplitude = 0.31f;
    constexpr float toneHz = 701.0f;
    std::vector<float> dry(static_cast<std::size_t>(blocks * blockSize));
    float maximumStep = 0.0f;
    float onTransitionStep = 0.0f;
    float offTransitionStep = 0.0f;
    float steadyWetStep = 0.0f;
    float previous = 0.0f;
    for (int blockIndex = 0; blockIndex < blocks; ++blockIndex) {
        if (blockIndex == bypassOnBlock)
            setParameter(*processor, "bypass", 1.0f);
        if (blockIndex == bypassOffBlock)
            setParameter(*processor, "bypass", 0.0f);
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto index = blockIndex * blockSize + sample;
            const auto value = toneAmplitude * std::sin(2.0f * static_cast<float>(M_PI) * toneHz
                                                        * static_cast<float>(index) / 48000.0f);
            dry[static_cast<std::size_t>(index)] = value;
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        juce::MidiBuffer midi;
        processor->processBlock(block, midi);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto output = block.getSample(0, sample);
            if (blockIndex != 0 || sample != 0) {
                const auto step = std::abs(output - previous);
                maximumStep = juce::jmax(maximumStep, step);
                if (blockIndex >= 4 && blockIndex < bypassOnBlock)
                    steadyWetStep = juce::jmax(steadyWetStep, step);
                if (blockIndex >= bypassOnBlock && blockIndex < bypassOnBlock + 8)
                    onTransitionStep = juce::jmax(onTransitionStep, step);
                if (blockIndex >= bypassOffBlock && blockIndex < bypassOffBlock + 8)
                    offTransitionStep = juce::jmax(offTransitionStep, step);
            }
            previous = output;
            const auto index = blockIndex * blockSize + sample;
            if (blockIndex >= 18 && blockIndex < bypassOffBlock && index >= latency) {
                require(std::abs(output - dry[static_cast<std::size_t>(index - latency)]) < 1.0e-4f,
                        "bypass output is not aligned to the reported dry latency");
            }
        }
    }

    // Bound the allowed step from the steepest slope either crossfade branch can
    // produce: the plugin's own steady wet output before the transition, and the
    // delayed dry tone. Equal-power mixing of two coherent branches can raise the
    // local slope by at most sqrt(2), so anything beyond that is a real click.
    const auto drySlope = toneAmplitude * 2.0f * static_cast<float>(M_PI) * toneHz / 48000.0f;
    require(steadyWetStep > 0.0f, "steady wet reference slope was not measured");
    const auto bound = juce::jmax(steadyWetStep, drySlope) * std::sqrt(2.0f) * 1.05f;
    require(onTransitionStep > 0.0f && offTransitionStep > 0.0f,
            "bypass transitions produced no measurable signal movement");
    require(onTransitionStep < bound, "engaging bypass exceeded the equal-power slope bound");
    require(offTransitionStep < bound, "releasing bypass exceeded the equal-power slope bound");
    require(maximumStep < bound, "bypass automation introduced a discontinuity");
    require(bound < 0.18f, "derived bypass bound is looser than the previous fixed threshold");
}

void testCorrelatedBypassRampPreservesUnity() {
    constexpr int blockSize = 128;
    constexpr int warmupBlocks = 16;
    constexpr int bypassOnBlock = warmupBlocks;
    constexpr int bypassOffBlock = bypassOnBlock + 8;
    constexpr int totalBlocks = bypassOffBlock + 8;
    constexpr float inputLevel = 0.25f;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 0.0f);
    setParameter(*processor, "yang", 0.0f);
    setParameter(*processor, "input", 0.0f);
    setParameter(*processor, "mix", 0.0f);
    setParameter(*processor, "output", 0.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", 1.0f);
    setParameter(*processor, "bypass", 0.0f);
    processor->prepareToPlay(48000.0, blockSize);

    float peakRatio = 0.0f;
    float minimumRatio = std::numeric_limits<float>::max();
    float largestStep = 0.0f;
    float previous = inputLevel;
    juce::MidiBuffer midi;
    for (int blockIndex = 0; blockIndex < totalBlocks; ++blockIndex) {
        if (blockIndex == bypassOnBlock)
            setParameter(*processor, "bypass", 1.0f);
        if (blockIndex == bypassOffBlock)
            setParameter(*processor, "bypass", 0.0f);

        juce::AudioBuffer<float> block(2, blockSize);
        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                block.setSample(channel, sample, inputLevel);
        processor->processBlock(block, midi);

        if (blockIndex >= warmupBlocks) {
            for (int sample = 0; sample < blockSize; ++sample) {
                const auto output = block.getSample(0, sample);
                const auto ratio = output / inputLevel;
                peakRatio = juce::jmax(peakRatio, ratio);
                minimumRatio = juce::jmin(minimumRatio, ratio);
                largestStep = juce::jmax(largestStep, std::abs(output - previous));
                previous = output;
            }
        } else {
            previous = block.getSample(0, blockSize - 1);
        }
    }

    if (minimumRatio < 0.99f || peakRatio > 1.01f) {
        std::cerr << "FAIL: correlated bypass ramp changed unity gain; range="
                  << minimumRatio << ".." << peakRatio << '\n';
        std::exit(EXIT_FAILURE);
    }
    require(largestStep < inputLevel * 0.01f,
            "correlated bypass automation introduced a discontinuity");
}

void testUserPresetSurvivesStateRoundTrip() {
    YinYengAudioProcessor source;
    setParameter(source, "yin", 0.333f);
    setParameter(source, "yang", 0.777f);
    setParameter(source, "quality", 2.0f);
    source.saveUserPreset("My Yin Yang");
    setParameter(source, "yin", 0.0f);
    setParameter(source, "yang", 0.0f);

    juce::MemoryBlock stateData;
    source.getStateInformation(stateData);
    YinYengAudioProcessor restored;
    restored.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    require(restored.loadUserPreset("My Yin Yang"), "user preset was not restored with processor state");
    require(std::abs(parameterWithId(restored, "yin").convertFrom0to1(parameterWithId(restored, "yin").getValue()) - 0.333f) < 1.0e-6f,
            "restored user preset changed Yin");
    require(std::abs(parameterWithId(restored, "yang").convertFrom0to1(parameterWithId(restored, "yang").getValue()) - 0.777f) < 1.0e-6f,
            "restored user preset changed Yang");
}

// Regression: save included analogFinish but load skipped it, so the toggle
// was lost on user-preset recall.
void testUserPresetRecallPreservesAnalogFinish() {
    YinYengAudioProcessor source;
    setParameter(source, "analogFinish", 1.0f);
    source.saveUserPreset("Finish On");
    setParameter(source, "analogFinish", 0.0f);

    juce::MemoryBlock stateData;
    source.getStateInformation(stateData);
    YinYengAudioProcessor restored;
    restored.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    require(restored.loadUserPreset("Finish On"), "user preset with finish did not load");
    require(parameterWithId(restored, "analogFinish").getValue() > 0.5f,
            "user preset recall lost the analog finish toggle");
}

// Regression (review 2026-10-23): link reroutes the yin macro onto the yang
// path, so a user preset saved with link on must recall link on, otherwise the
// recalled preset sounds different from the one that was stored.
void testUserPresetRecallPreservesLink() {
    YinYengAudioProcessor source;
    setParameter(source, "yin", 0.6f);
    setParameter(source, "yang", 0.1f);
    setParameter(source, "link", 1.0f);
    source.saveUserPreset("Linked");
    setParameter(source, "link", 0.0f);

    juce::MemoryBlock stateData;
    source.getStateInformation(stateData);
    YinYengAudioProcessor restored;
    restored.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    require(restored.loadUserPreset("Linked"), "linked user preset did not load");
    require(parameterWithId(restored, "link").getValue() > 0.5f,
            "user preset recall lost the link toggle");

    // A preset stored with link off must also switch an active link off.
    setParameter(restored, "link", 0.0f);
    restored.saveUserPreset("Unlinked");
    setParameter(restored, "link", 1.0f);
    require(restored.loadUserPreset("Unlinked"), "unlinked user preset did not load");
    require(parameterWithId(restored, "link").getValue() < 0.5f,
            "user preset recall left a stale link engaged");
}

void testMissingUserPresetParameterUsesItsDefault() {
    const juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    setParameter(processor, "punish", 1.0f);
    require(processor.saveUserPreset("Legacy"), "setup: user preset save failed");
    auto presets = processor.parameters.state.getChildWithName("PRESETS");
    require(presets.isValid() && presets.getNumChildren() > 0, "setup: embedded preset missing");
    presets.getChild(0).removeProperty("punish", nullptr);
    setParameter(processor, "punish", 1.0f);
    require(processor.loadUserPreset("Legacy"), "legacy user preset did not load");
    require(parameterWithId(processor, "punish").getValue() < 0.5f,
            "legacy user preset leaked the live Punish value");

    YinYengAudioProcessorEditor editor(processor);
    setParameter(processor, "punish", 1.0f);
    require(processor.loadUserPreset("Legacy"), "legacy user preset did not load in the editor");
    EditorTestAccess::tick(editor);
    require(!EditorTestAccess::isPresetModified(editor),
            "newly recalled legacy preset was marked modified");
}

// Regression (review 2026-10-23): factory presets store independent yin/yang
// values; an engaged link would silently replace the preset's yang with yin.
void testFactoryPresetDisengagesLink() {
    YinYengAudioProcessor processor;
    setParameter(processor, "link", 1.0f);
    processor.setCurrentProgram(1);
    require(parameterWithId(processor, "link").getValue() < 0.5f,
            "factory preset recall left link engaged over the preset's yang value");
}

// pluginval issue #160: its state-restoration test randomises float
// parameters and keeps the randomised leftovers in the live instance before
// the restore, then compares every parameter with a generic tolerance. A bool
// parameter is therefore reported as "not restored" when its normalised value
// is any non-binary remnant such as 0.758. The host-facing behaviour that
// matters is the >= 0.5 decision boundary, so pin it explicitly here.
void testBoolDecisionBoundarySurvivesRestoreOverFuzzedValue() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto& autoGain = parameterWithId(*processor, "autoGain");
    autoGain.setValueNotifyingHost(0.758133f);
    require(autoGain.getValue() > 0.5f, "setup: fuzzed value did not land above the boundary");

    juce::MemoryBlock stateData;
    processor->getStateInformation(stateData);
    std::unique_ptr<juce::AudioProcessor> restored(createPluginFilter());
    restored->setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
    auto& restoredAutoGain = parameterWithId(*restored, "autoGain");
    require(restoredAutoGain.getValue() > 0.5f,
            "autoGain decision boundary flipped across a state round trip");
    require(restoredAutoGain.convertFrom0to1(restoredAutoGain.getValue()) == 1.0f,
            "autoGain did not report the enabled state after restore");
}

// Regression: sanitize() used to clamp without snapping, so a fractional
// AudioParameterChoice survived restore — the ComboBox showed one tier while
// qualityIndex() selected another.
void testFractionalChoiceStateIsSnappedToLegalValue() {
    YinYengAudioProcessor probe;
    auto poisoned = probe.parameters.copyState();
    bool found = false;
    for (auto child : poisoned) {
        if (child.getType() == juce::Identifier("PARAM")
            && child.getProperty("id").toString() == "quality") {
            child.setProperty("value", 1.5, nullptr);
            found = true;
        }
    }
    require(found, "no quality PARAM in the probe state");
    const auto sanitized = PluginTestAccess::validatedState(probe, poisoned);
    for (auto child : sanitized) {
        if (child.getType() == juce::Identifier("PARAM")
            && child.getProperty("id").toString() == "quality") {
            const auto value = static_cast<float>(child.getProperty("value"));
            require(std::abs(value - 1.0f) < 1.0e-6f || std::abs(value - 2.0f) < 1.0e-6f,
                    "fractional quality was not snapped to a legal tier");
            return;
        }
    }
    require(false, "sanitized state lost the quality PARAM");
}

void testBoolParametersSnapFractionalHostValues() {
    YinYengAudioProcessor processor;
    auto& autoGain = parameterWithId(processor, "autoGain");
    require(autoGain.getValue() == 0.0f && autoGain.getDefaultValue() == 0.0f, "Auto Gain does not start off");
    autoGain.setValueNotifyingHost(0.758133f);
    require(autoGain.getValue() == 1.0f, "autoGain kept a fractional host value");
    autoGain.setValueNotifyingHost(0.25f);
    require(autoGain.getValue() == 0.0f, "autoGain kept a fractional host value below the boundary");
    auto& bypass = parameterWithId(processor, "bypass");
    bypass.setValueNotifyingHost(0.9f);
    require(bypass.getValue() == 1.0f, "bypass kept a fractional host value");
    bypass.setValueNotifyingHost(0.499999f);
    require(bypass.getValue() == 0.0f, "bypass kept a fractional host value below the boundary");
}

void setParameter(juce::AudioProcessor& processor, const juce::String& id, float value) {
    auto& parameter = parameterWithId(processor, id);
    parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
}

void testCorruptStateValuesAreSanitized() {
    YinYengAudioProcessor probe;
    auto poisoned = probe.parameters.copyState();
    require(poisoned.getNumChildren() > 0, "APVTS state has no PARAM children to poison");
    poisoned.setProperty("selectedFactoryPreset", 1.0e300, nullptr);
    poisoned.setProperty("factoryPresetApplied", std::numeric_limits<double>::quiet_NaN(), nullptr);

    int poisonedParams = 0;
    for (auto child : poisoned) {
        if (child.getType() != juce::Identifier("PARAM"))
            continue;
        const auto id = child.getProperty("id").toString();
        if (id == "yin")
            child.setProperty("value", std::numeric_limits<double>::quiet_NaN(), nullptr);
        else if (id == "yang")
            child.setProperty("value", std::numeric_limits<double>::infinity(), nullptr);
        else if (id == "input")
            child.setProperty("value", -1.0e9, nullptr);
        else if (id == "output")
            child.setProperty("value", 1.0e9, nullptr);
        else if (id == "mix")
            child.setProperty("value", 42.0, nullptr);
        else if (id == "quality")
            child.setProperty("value", 99.0, nullptr);
        else
            continue;
        ++poisonedParams;
    }
    require(poisonedParams == 6, "state poisoning did not reach the expected parameters");

    auto poisonedPreset = juce::ValueTree("PRESET");
    poisonedPreset.setProperty("name", "Corrupt", nullptr);
    poisonedPreset.setProperty("yin", std::numeric_limits<double>::quiet_NaN(), nullptr);
    poisonedPreset.setProperty("yang", 500.0, nullptr);
    auto presetTree = poisoned.getChildWithName("PRESETS");
    if (!presetTree.isValid()) {
        presetTree = juce::ValueTree("PRESETS");
        poisoned.addChild(presetTree, -1, nullptr);
    }
    presetTree.addChild(poisonedPreset, -1, nullptr);

    const auto sanitized = PluginTestAccess::validatedState(probe, poisoned);
    const auto sanitizedProgram = static_cast<int>(sanitized.getProperty("selectedFactoryPreset", 0));
    require(sanitizedProgram >= 0 && sanitizedProgram < probe.getNumPrograms(),
            "sanitized state kept an out-of-range factory preset index");
    require(!static_cast<bool>(sanitized.getProperty("factoryPresetApplied", false)),
            "sanitized state kept a non-finite factoryPresetApplied flag");
    for (auto child : sanitized) {
        if (child.getType() != juce::Identifier("PARAM"))
            continue;
        const auto id = child.getProperty("id").toString();
        const auto* parameter = probe.parameters.getParameter(id);
        require(parameter != nullptr, "sanitized state references an unknown parameter");
        const auto value = static_cast<float>(child.getProperty("value"));
        const auto range = parameter->getNormalisableRange();
        require(std::isfinite(value), "sanitized state kept a non-finite parameter value");
        require(value >= range.start - 1.0e-6f && value <= range.end + 1.0e-6f,
                "sanitized state kept an out-of-range parameter value");
        const auto snapped = range.snapToLegalValue(value);
        require(std::abs(value - snapped) < 1.0e-6f,
                (std::string("sanitized state kept a non-legal value for ") + id.toStdString()).c_str());
    }

    const auto sanitizedPreset = sanitized.getChildWithName("PRESETS")
                                     .getChildWithProperty("name", juce::var("Corrupt"));
    require(sanitizedPreset.isValid(), "sanitized state dropped the user preset tree");
    for (const auto& id : { "yin", "yang" }) {
        const auto* parameter = probe.parameters.getParameter(id);
        const auto value = static_cast<float>(sanitizedPreset.getProperty(id));
        const auto range = parameter->getNormalisableRange();
        require(std::isfinite(value) && value >= range.start - 1.0e-6f && value <= range.end + 1.0e-6f,
                "sanitized user preset kept a corrupt value");
    }

    juce::MemoryBlock poisonedData;
    juce::AudioPluginInstance::copyXmlToBinary(*poisoned.createXml(), poisonedData);
    YinYengAudioProcessor restored;
    restored.setStateInformation(poisonedData.getData(), static_cast<int>(poisonedData.getSize()));
    for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "bypass" }) {
        auto& parameter = parameterWithId(restored, id);
        const auto value = parameter.convertFrom0to1(parameter.getValue());
        const auto range = parameter.getNormalisableRange();
        require(std::isfinite(value), "restoring corrupt state left a non-finite live parameter");
        require(value >= range.start - 1.0e-6f && value <= range.end + 1.0e-6f,
                "restoring corrupt state left an out-of-range live parameter");
    }

    restored.prepareToPlay(48000.0, 128);
    juce::AudioBuffer<float> block(2, 128);
    for (int sample = 0; sample < 128; ++sample) {
        const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 220.0f
                                            * static_cast<float>(sample) / 48000.0f);
        block.setSample(0, sample, value);
        block.setSample(1, sample, value);
    }
    juce::MidiBuffer midi;
    restored.processBlock(block, midi);
    for (int sample = 0; sample < 128; ++sample)
        require(std::isfinite(block.getSample(0, sample)) && std::isfinite(block.getSample(1, sample)),
                "restoring corrupt state produced non-finite audio");
}

float peakAfterSilentRun(int blockSize, int totalSilentSamples) {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 0.0f);
    setParameter(*processor, "yang", 0.0f);
    setParameter(*processor, "mix", 0.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", 0.0f);
    processor->prepareToPlay(48000.0, blockSize);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> excite(2, blockSize);
    for (int sample = 0; sample < blockSize; ++sample) {
        excite.setSample(0, sample, 0.9f);
        excite.setSample(1, sample, 0.9f);
    }
    processor->processBlock(excite, midi);

    for (int rendered = 0; rendered < totalSilentSamples; rendered += blockSize) {
        juce::AudioBuffer<float> silence(2, blockSize);
        silence.clear();
        processor->processBlock(silence, midi);
    }
    return dynamic_cast<const YinYengAudioProcessor&>(*processor).getInputPeak();
}

void testMeterDecayIsBlockSizeIndependent() {
    constexpr int totalSilentSamples = 24576;
    const auto smallBlockPeak = peakAfterSilentRun(64, totalSilentSamples);
    const auto largeBlockPeak = peakAfterSilentRun(512, totalSilentSamples);
    require(smallBlockPeak > 0.0f && largeBlockPeak > 0.0f, "meter decayed to zero before comparison");
    require(smallBlockPeak < 0.9f && largeBlockPeak < 0.9f, "meter did not decay during silence");
    const auto relative = std::abs(smallBlockPeak - largeBlockPeak)
        / juce::jmax(smallBlockPeak, largeBlockPeak);
    require(relative < 0.05f, "meter decay depends on the host block size");

    const auto expected = 0.9f * std::exp(-static_cast<float>(totalSilentSamples) / (48000.0f * 0.350f));
    require(std::abs(smallBlockPeak - expected) / expected < 0.15f,
            "meter decay does not follow the 350 ms time constant");
}

std::unique_ptr<juce::AudioProcessor> makePreparedQualityProcessor(int quality, double sampleRate) {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 1.0f);
    setParameter(*processor, "yang", 1.0f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", static_cast<float>(quality));
    processor->prepareToPlay(sampleRate, 128);
    return processor;
}

void renderToneBlock(juce::AudioProcessor& processor, int blockIndex, std::vector<float>& output,
                     float frequencyHz = 997.0f, double sampleRate = 48000.0) {
    juce::AudioBuffer<float> block(2, 128);
    for (int sample = 0; sample < 128; ++sample) {
        const auto index = blockIndex * 128 + sample;
        const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * frequencyHz
                                            * static_cast<float>(index) / static_cast<float>(sampleRate));
        block.setSample(0, sample, value);
        block.setSample(1, sample, value);
    }
    juce::MidiBuffer midi;
    processor.processBlock(block, midi);
    for (int sample = 0; sample < 128; ++sample)
        output[static_cast<std::size_t>(blockIndex * 128 + sample)] = block.getSample(0, sample);
}

void testResetClearsPreparedAudioAndTransitionState() {
    constexpr int blockSize = 128;
    auto processor = makePreparedQualityProcessor(0);
    auto& concrete = dynamic_cast<YinYengAudioProcessor&>(*processor);
    juce::MidiBuffer midi;
    int renderedBlock = 0;
    const auto processExcitation = [&] {
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto index = renderedBlock * blockSize + sample;
            const auto value = 0.7f * std::sin(2.0f * static_cast<float>(M_PI) * 997.0f
                                              * static_cast<float>(index) / 48000.0f);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        processor->processBlock(block, midi);
        ++renderedBlock;
    };

    for (int block = 0; block < 2; ++block)
        processExcitation();
    setParameter(*processor, "quality", 1.0f);
    for (int block = 0; block < 8; ++block)
        processExcitation();
    setParameter(*processor, "quality", 2.0f);
    for (int block = 0; block < 8; ++block)
        processExcitation();
    setParameter(*processor, "bypass", 1.0f);
    setParameter(*processor, "quality", 0.0f);
    processExcitation();
    setParameter(*processor, "quality", 1.0f);
    processExcitation();

    require(PluginTestAccess::inputHistorySize(concrete) > 0,
            "reset test did not populate input history");
    require(PluginTestAccess::isCrossfading(concrete)
                && PluginTestAccess::pendingQuality(concrete) == 1,
            "reset test did not create an in-flight transition with a pending quality");
    require(PluginTestAccess::bypassDryMix(concrete) > 0.0f
                && PluginTestAccess::bypassDryMix(concrete) < 1.0f,
            "reset test did not stop inside the bypass ramp");
    require(concrete.getInputPeak() > 0.0f && concrete.getOutputPeak() > 0.0f,
            "reset test did not populate meter state");

    const auto qualityBeforeReset = parameterWithId(*processor, "quality").getValue();
    const auto bypassBeforeReset = parameterWithId(*processor, "bypass").getValue();
    processor->reset();

    require(parameterWithId(*processor, "quality").getValue() == qualityBeforeReset
                && parameterWithId(*processor, "bypass").getValue() == bypassBeforeReset,
            "reset changed public parameter values");
    require(PluginTestAccess::inputHistoryWritePosition(concrete) == 0
                && PluginTestAccess::inputHistorySize(concrete) == 0,
            "reset did not clear input history counters");
    const auto silenceSamples = processor->getLatencySamples() + blockSize;
    for (int quality = 0; quality < 3; ++quality) {
        require(PluginTestAccess::renderQualityPathSilence(concrete, quality, silenceSamples) < 1.0e-7f,
                "reset left non-zero audio in a quality path");
    }

    float hostSilencePeak = 0.0f;
    for (int rendered = 0; rendered < silenceSamples; rendered += blockSize) {
        juce::AudioBuffer<float> silence(2, blockSize);
        silence.clear();
        processor->processBlock(silence, midi);
        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                hostSilencePeak = juce::jmax(hostSilencePeak, std::abs(silence.getSample(channel, sample)));
    }
    require(hostSilencePeak < 1.0e-7f, "reset left non-zero audio in the host processing path");
    require(PluginTestAccess::activeQuality(concrete) == 1
                && PluginTestAccess::transitionFrom(concrete) == 1
                && PluginTestAccess::transitionTo(concrete) == 1
                && PluginTestAccess::transitionPosition(concrete) == 0
                && PluginTestAccess::pendingQuality(concrete) == -1
                && !PluginTestAccess::isCrossfading(concrete),
            "reset did not synchronize the quality transition to the current parameter");
    require(std::abs(PluginTestAccess::bypassDryMix(concrete) - 1.0f) < 1.0e-7f,
            "reset did not synchronize the bypass ramp to the current parameter");
    require(concrete.getInputPeak() == 0.0f && concrete.getOutputPeak() == 0.0f
                && concrete.getAutoGainCompensationDb() == 0.0f,
            "reset did not clear meter snapshots");
}

std::vector<float> renderStaticQuality(int quality, int blocks, float frequencyHz = 997.0f,
                                       double sampleRate = 48000.0) {
    auto processor = makePreparedQualityProcessor(quality, sampleRate);
    std::vector<float> output(static_cast<std::size_t>(blocks * 128));
    for (int blockIndex = 0; blockIndex < blocks; ++blockIndex)
        renderToneBlock(*processor, blockIndex, output, frequencyHz, sampleRate);
    return output;
}

void requireBlockMatches(const std::vector<float>& actual, const std::vector<float>& expected,
                         int blockIndex, const char* message) {
    const auto firstSample = static_cast<std::size_t>(blockIndex * 128);
    for (std::size_t sample = firstSample; sample < firstSample + 128; ++sample)
        require(std::abs(actual[sample] - expected[sample]) < 1.0e-5f, message);
}

std::vector<float> renderQuality(int quality, float frequencyHz, std::size_t samples,
                                 float* largestStep = nullptr,
                                 float inputAmplitude = 0.30f,
                                 float yin = 1.0f, float yang = 1.0f,
                                 bool link = false) {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    constexpr double sampleRate = 48000.0;
    processor->prepareToPlay(sampleRate, 128);
    setParameter(*processor, "yin", yin);
    setParameter(*processor, "yang", yang);
    setParameter(*processor, "link", link ? 1.0f : 0.0f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", static_cast<float>(quality));

    std::vector<float> output(samples);
    float previous = 0.0f;
    float maxStep = 0.0f;
    for (std::size_t offset = 0; offset < samples; offset += 128) {
        const auto count = static_cast<int>(std::min<std::size_t>(128, samples - offset));
        juce::AudioBuffer<float> block(2, count);
        for (int sample = 0; sample < count; ++sample) {
            const auto index = offset + static_cast<std::size_t>(sample);
            const auto value = inputAmplitude
                             * std::sin(2.0f * static_cast<float>(M_PI) * frequencyHz
                                        * static_cast<float>(index) / static_cast<float>(sampleRate));
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }

        juce::MidiBuffer midi;
        processor->processBlock(block, midi);
        for (int sample = 0; sample < count; ++sample) {
            const auto value = block.getSample(0, sample);
            output[offset + static_cast<std::size_t>(sample)] = value;
            if (offset + static_cast<std::size_t>(sample) > 0)
                maxStep = std::max(maxStep, std::abs(value - previous));
            previous = value;
        }
    }
    if (largestStep != nullptr)
        *largestStep = maxStep;
    return output;
}

float toneMagnitude(const std::vector<float>& signal, std::size_t start, float frequencyHz) {
    constexpr float sampleRate = 48000.0f;
    double cosine = 0.0;
    double sine = 0.0;
    const auto count = signal.size() - start;
    for (std::size_t index = start; index < signal.size(); ++index) {
        const auto phase = 2.0 * M_PI * static_cast<double>(frequencyHz)
            * static_cast<double>(index) / static_cast<double>(sampleRate);
        cosine += static_cast<double>(signal[index]) * std::cos(phase);
        sine += static_cast<double>(signal[index]) * std::sin(phase);
    }
    return static_cast<float>(std::sqrt(cosine * cosine + sine * sine) / static_cast<double>(count));
}

float foldedAliasRatio(const std::vector<float>& signal, std::size_t start, float frequencyHz) {
    constexpr float sampleRate = 48000.0f;
    constexpr int maximumOrder = 32;
    // A non-positive or super-Nyquist fundamental would make the in-band scan
    // below loop forever; report a saturated ratio so callers fail loudly.
    if (frequencyHz <= 0.0f || frequencyHz >= sampleRate * 0.5f)
        return 1.0f;
    const auto fundamental = toneMagnitude(signal, start, frequencyHz);
    std::vector<float> inBand;
    for (int order = 1; order * frequencyHz < sampleRate * 0.5f; ++order)
        inBand.push_back(order * frequencyHz);

    std::vector<float> measured;
    double energy = 0.0;
    for (int order = 2; order <= maximumOrder; ++order) {
        const auto harmonic = order * frequencyHz;
        if (harmonic <= sampleRate * 0.5f)
            continue;
        const auto remainder = std::fmod(harmonic, sampleRate);
        const auto alias = remainder > sampleRate * 0.5f
            ? sampleRate - remainder
            : remainder;
        if (alias <= 0.0f || alias >= sampleRate * 0.5f)
            continue;
        const auto isInBand = std::any_of(inBand.begin(), inBand.end(), [alias](float candidate) {
            return std::abs(alias - candidate) < 1.0f;
        });
        const auto isMeasured = std::any_of(measured.begin(), measured.end(), [alias](float candidate) {
            return std::abs(alias - candidate) < 1.0f;
        });
        if (isInBand || isMeasured)
            continue;
        measured.push_back(alias);
        const auto magnitude = toneMagnitude(signal, start, alias);
        energy += static_cast<double>(magnitude) * magnitude;
    }
    return static_cast<float>(std::sqrt(energy) / std::max(fundamental, 1.0e-12f));
}

void testCommercialQualityModesAndQueuedSwitching() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    const auto* quality = dynamic_cast<const juce::AudioParameterChoice*>(&parameterWithId(*processor, "quality"));
    require(quality != nullptr, "quality is not a choice parameter");
    require(quality->choices == juce::StringArray { "Eco", "Normal", "High" },
            "quality choices are not Eco, Normal, High");

    constexpr std::size_t samples = 16384;
    constexpr float aliasProbeAmplitude = 0.80f;
    const auto eco = renderQuality(0, 14000.0f, samples, nullptr, aliasProbeAmplitude);
    const auto normal = renderQuality(1, 14000.0f, samples, nullptr, aliasProbeAmplitude);
    const auto high = renderQuality(2, 14000.0f, samples, nullptr, aliasProbeAmplitude);
    const auto ecoAlias = foldedAliasRatio(eco, 4096, 14000.0f);
    const auto normalAlias = foldedAliasRatio(normal, 4096, 14000.0f);
    const auto highAlias = foldedAliasRatio(high, 4096, 14000.0f);
    std::cout << "  alias energy eco=" << ecoAlias
              << " normal=" << normalAlias
              << " high=" << highAlias << '\n';
    require(normalAlias < ecoAlias * 0.90f,
            "Normal quality did not reduce alias energy against Eco");
    // Normal and High now both sit near the measurement floor for this probe,
    // so requiring a further 10% reduction between them compares numerical
    // noise. Hold High to Normal's standard plus an absolute ceiling instead.
    require(highAlias < ecoAlias * 0.90f,
            "High quality did not reduce alias energy against Eco");
    // ``foldedAliasRatio`` is already normalized to the measured fundamental.
    // Keep the absolute floor in ratio space; multiplying by the raw bin
    // magnitude would apply the normalization a second time.
    require(highAlias < 3.0e-4f,
            "High quality folded alias ratio exceeded the -70 dB quality floor");

    int reportedLatency = -1;
    for (int qualityIndex = 0; qualityIndex < 3; ++qualityIndex) {
        std::unique_ptr<juce::AudioProcessor> latencyProcessor(createPluginFilter());
        setParameter(*latencyProcessor, "quality", static_cast<float>(qualityIndex));
        latencyProcessor->prepareToPlay(48000.0, 128);
        const auto latency = latencyProcessor->getLatencySamples();
        require(latency > 0, "quality modes report no latency");
        if (reportedLatency < 0)
            reportedLatency = latency;
        else
            require(latency == reportedLatency, "quality modes report unequal latency");
    }

    float maxStep = 0.0f;
    std::unique_ptr<juce::AudioProcessor> switchingProcessor(createPluginFilter());
    setParameter(*switchingProcessor, "yin", 1.0f);
    setParameter(*switchingProcessor, "yang", 1.0f);
    setParameter(*switchingProcessor, "mix", 1.0f);
    setParameter(*switchingProcessor, "autoGain", 0.0f);
    setParameter(*switchingProcessor, "quality", 0.0f);
    switchingProcessor->prepareToPlay(48000.0, 128);
    float previous = 0.0f;
    // Normal is requested first and High is queued before Normal's 15 ms
    // fade completes. Wait through both fades before requesting Eco so this
    // exercises the complete 0 -> 1 -> 2 -> 0 path.
    for (int blockIndex = 0; blockIndex < 24; ++blockIndex) {
        if (blockIndex == 1) setParameter(*switchingProcessor, "quality", 1.0f);
        if (blockIndex == 2) setParameter(*switchingProcessor, "quality", 2.0f);
        if (blockIndex == 13) setParameter(*switchingProcessor, "quality", 0.0f);
        juce::AudioBuffer<float> block(2, 128);
        for (int sample = 0; sample < 128; ++sample) {
            const auto index = blockIndex * 128 + sample;
            const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 997.0f
                                                * static_cast<float>(index) / 48000.0f);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        juce::MidiBuffer midi;
        switchingProcessor->processBlock(block, midi);
        for (int sample = 0; sample < 128; ++sample) {
            const auto value = block.getSample(0, sample);
            if (blockIndex != 0 || sample != 0)
                maxStep = std::max(maxStep, std::abs(value - previous));
            previous = value;
        }
    }
    const auto normalReference = renderStaticQuality(1, 24);
    float normalMaxSlope = 0.0f;
    for (std::size_t sample = 1; sample < normalReference.size(); ++sample)
        normalMaxSlope = juce::jmax(normalMaxSlope,
                                    std::abs(normalReference[sample] - normalReference[sample - 1]));
    require(maxStep < normalMaxSlope * std::sqrt(2.0f) + 0.01f,
            "queued quality switching exceeded the equal-power discontinuity bound");
}

void testQueuedQualityCompletionAndCancellation() {
    constexpr int blocks = 22;
    auto queuedProcessor = makePreparedQualityProcessor(0);
    std::vector<float> queuedOutput(static_cast<std::size_t>(blocks * 128));
    for (int blockIndex = 0; blockIndex < blocks; ++blockIndex) {
        if (blockIndex == 1) setParameter(*queuedProcessor, "quality", 1.0f);
        if (blockIndex == 2) setParameter(*queuedProcessor, "quality", 2.0f);
        if (blockIndex == 14) setParameter(*queuedProcessor, "quality", 0.0f);
        renderToneBlock(*queuedProcessor, blockIndex, queuedOutput);
        if (blockIndex == 13) {
            const auto& highState = dynamic_cast<const YinYengAudioProcessor&>(*queuedProcessor);
            require(PluginTestAccess::activeQuality(highState) == 2
                        && !PluginTestAccess::isCrossfading(highState),
                    "queued High did not become the active completed quality");
        }
    }
    const auto& queuedState = dynamic_cast<const YinYengAudioProcessor&>(*queuedProcessor);
    require(PluginTestAccess::activeQuality(queuedState) == 0
                && !PluginTestAccess::isCrossfading(queuedState),
            "Eco did not complete after queued High");
    // Reference: the same Eco -> Normal switch with no High request at all. A
    // cancelled queue must leave exactly that trajectory audible.
    auto referenceProcessor = makePreparedQualityProcessor(0);
    std::vector<float> normalReference(14 * 128);
    for (int blockIndex = 0; blockIndex < 14; ++blockIndex) {
        if (blockIndex == 1) setParameter(*referenceProcessor, "quality", 1.0f);
        renderToneBlock(*referenceProcessor, blockIndex, normalReference, 14000.0f);
    }
    auto cancellationProcessor = makePreparedQualityProcessor(0);
    std::vector<float> cancellationOutput(14 * 128);
    for (int blockIndex = 0; blockIndex < 14; ++blockIndex) {
        if (blockIndex == 1) setParameter(*cancellationProcessor, "quality", 1.0f);
        if (blockIndex == 2) setParameter(*cancellationProcessor, "quality", 2.0f);
        if (blockIndex == 3) setParameter(*cancellationProcessor, "quality", 1.0f);
        renderToneBlock(*cancellationProcessor, blockIndex, cancellationOutput, 14000.0f);
        if (blockIndex == 3) {
            const auto& cancellationState = dynamic_cast<const YinYengAudioProcessor&>(*cancellationProcessor);
            require(PluginTestAccess::pendingQuality(cancellationState) == -1,
                    "restoring Normal did not cancel queued High");
        }
    }
    requireBlockMatches(cancellationOutput, normalReference, 10,
                        "restoring Normal did not cancel queued High");
}

void testRapidQualityReversal() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 1.0f);
    setParameter(*processor, "yang", 1.0f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", 0.0f);
    processor->prepareToPlay(48000.0, 128);

    float previous = 0.0f;
    float maxStep = 0.0f;
    for (int blockIndex = 0; blockIndex < 12; ++blockIndex) {
        if (blockIndex == 1) setParameter(*processor, "quality", 1.0f);
        if (blockIndex == 2) setParameter(*processor, "quality", 0.0f);
        juce::AudioBuffer<float> block(2, 128);
        for (int sample = 0; sample < 128; ++sample) {
            const auto index = blockIndex * 128 + sample;
            const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 997.0f
                                                * static_cast<float>(index) / 48000.0f);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        juce::MidiBuffer midi;
        processor->processBlock(block, midi);
        for (int sample = 0; sample < 128; ++sample) {
            const auto value = block.getSample(0, sample);
            if (blockIndex != 0 || sample != 0)
                maxStep = std::max(maxStep, std::abs(value - previous));
            previous = value;
        }
    }
    require(maxStep < 0.40f, "rapid quality reversal produced a discontinuity");
}

void testLargeBlocksAreProcessedInPreparedSizeChunks() {
    constexpr int preparedBlockSize = 64;
    constexpr int largeBlockSize = 512;
    auto wholeBlockProcessor = makePreparedQualityProcessor(0);
    wholeBlockProcessor->releaseResources();
    wholeBlockProcessor->prepareToPlay(48000.0, preparedBlockSize);
    auto chunkedProcessor = makePreparedQualityProcessor(0);
    chunkedProcessor->releaseResources();
    chunkedProcessor->prepareToPlay(48000.0, preparedBlockSize);

    juce::AudioBuffer<float> wholeBlock(2, largeBlockSize);
    for (int sample = 0; sample < largeBlockSize; ++sample) {
        const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 997.0f
                                            * static_cast<float>(sample) / 48000.0f);
        wholeBlock.setSample(0, sample, value);
        wholeBlock.setSample(1, sample, value);
    }
    auto expected = wholeBlock;
    juce::MidiBuffer midi;
    wholeBlockProcessor->processBlock(wholeBlock, midi);
    for (int offset = 0; offset < largeBlockSize; offset += preparedBlockSize) {
        juce::AudioBuffer<float> chunk(2, preparedBlockSize);
        for (int channel = 0; channel < 2; ++channel)
            chunk.copyFrom(channel, 0, expected, channel, offset, preparedBlockSize);
        chunkedProcessor->processBlock(chunk, midi);
        for (int channel = 0; channel < 2; ++channel)
            expected.copyFrom(channel, offset, chunk, channel, 0, preparedBlockSize);
    }

    float largestStep = 0.0f;
    for (int sample = 0; sample < largeBlockSize; ++sample) {
        require(std::abs(wholeBlock.getSample(0, sample) - expected.getSample(0, sample)) < 1.0e-5f,
                "large block left an unprocessed suffix");
        if (sample > 0)
            largestStep = juce::jmax(largestStep, std::abs(wholeBlock.getSample(0, sample)
                                                             - wholeBlock.getSample(0, sample - 1)));
    }
    require(largestStep < 0.40f, "chunked large block produced a discontinuity");
}

void testEcoDoesNotContinuouslyRunHigherQualityPaths() {
    auto processor = makePreparedQualityProcessor(0);
    auto& concrete = dynamic_cast<YinYengAudioProcessor&>(*processor);
    juce::MidiBuffer midi;
    for (int blockIndex = 0; blockIndex < 8; ++blockIndex) {
        juce::AudioBuffer<float> block(2, 128);
        block.clear();
        processor->processBlock(block, midi);
    }
    require(PluginTestAccess::processCalls(concrete, 0) == 8,
            "Eco did not process its active path exactly once per block");
    require(PluginTestAccess::processCalls(concrete, 1) == 0,
            "Eco continuously processed Normal");
    require(PluginTestAccess::processCalls(concrete, 2) == 0,
            "Eco continuously processed High");
}

// Long digital silence skips the oversampled DSP. The skip must start only
// after the tail is inaudible, and the first tone after it must sound like the
// first tone of a fresh run.
void testLongSilenceSkipsDspAndResumes() {
    constexpr int blockSize = 128;
    constexpr int toneBlocks = 188;     // ~0.5 s
    constexpr int silenceBlocks = 4500; // 12 s: the YANG capacitor tail needs ~5 s to pass -100 dBFS
    const auto renderTone = [](juce::AudioProcessor& processor, int blockIndex) {
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto t = static_cast<float>(blockIndex * blockSize + sample) / 48000.0f;
            const auto value = 0.5f * std::sin(2.0f * static_cast<float>(M_PI) * 220.0f * t);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        juce::MidiBuffer midi;
        processor.processBlock(block, midi);
        return block.getMagnitude(0, blockSize);
    };

    auto processor = makePreparedQualityProcessor(1);
    auto fresh = makePreparedQualityProcessor(1);
    auto& concrete = dynamic_cast<YinYengAudioProcessor&>(*processor);
    std::vector<float> freshPeaks;
    for (int blockIndex = 0; blockIndex < toneBlocks; ++blockIndex) {
        renderTone(*processor, blockIndex);
        freshPeaks.push_back(renderTone(*fresh, blockIndex));
    }

    juce::MidiBuffer midi;
    float peakBeforeSkip = 1.0f;
    float peakWhileSkipping = 0.0f;
    float largestTailStep = 0.0f;
    float previousSample = 0.0f;
    for (int blockIndex = 0; blockIndex < silenceBlocks; ++blockIndex) {
        juce::AudioBuffer<float> block(2, blockSize);
        block.clear();
        const auto wasSkipping = PluginTestAccess::isSkippingSilence(concrete, 1);
        processor->processBlock(block, midi);
        const auto peak = block.getMagnitude(0, blockSize);
        if (wasSkipping)
            peakWhileSkipping = juce::jmax(peakWhileSkipping, peak);
        else if (PluginTestAccess::isSkippingSilence(concrete, 1))
            peakBeforeSkip = peak;
        // The YANG circuit once dropped its capacitor charge as a step ~1 s
        // into silence (a -50 dBFS thump); the decaying tail must stay smooth.
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto value = block.getSample(0, sample);
            if (blockIndex >= 188) // 0.5 s in, past the release of the tone itself
                largestTailStep = juce::jmax(largestTailStep, std::abs(value - previousSample));
            previousSample = value;
        }
    }
    require(PluginTestAccess::isSkippingSilence(concrete, 1), "long silence did not skip the DSP");
    require(peakBeforeSkip < 1.0e-5f, "silence skip cut a tail above -100 dBFS");
    require(peakWhileSkipping == 0.0f, "skipped silence produced non-zero output");
    const auto originalOutput = parameterWithId(*processor, "output").getValue();
    setParameter(*processor, "output", -6.0f);
    PluginTestAccess::renderQualityPathSilence(concrete, 1, 1024);
    require(std::abs(PluginTestAccess::pathOutputDb(concrete, 1) + 6.0f) < 1.0e-4f,
            "skipped path did not receive output automation");
    parameterWithId(*processor, "output").setValueNotifyingHost(originalOutput);
    PluginTestAccess::renderQualityPathSilence(concrete, 1, 1024);
    require(largestTailStep < 1.0e-5f, "the silent tail contains a step");

    for (int blockIndex = 0; blockIndex < toneBlocks; ++blockIndex) {
        const auto peak = renderTone(*processor, blockIndex);
        if (blockIndex >= 20) {
            require(std::abs(peak - freshPeaks[static_cast<std::size_t>(blockIndex)])
                        < 0.02f * freshPeaks[static_cast<std::size_t>(blockIndex)],
                    "tone after skipped silence differs from a fresh run");
        }
    }
    require(!PluginTestAccess::isSkippingSilence(concrete, 1), "tone did not end the silence skip");
}

// A host may stop calling the plug-in once the reported tail has passed, so the
// tail must outlast the decay to the -100 dBFS level the silence skip also uses.
// This is the measured worst case: 40 Hz at +24 dB input, 6.56 s to -100 dBFS.
void testReportedTailCoversTheDecay() {
    constexpr int blockSize = 128;
    for (const auto& [quality, sampleRate] : { std::pair { 1, 48000.0 }, std::pair { 2, 96000.0 } }) {
        auto processor = makePreparedQualityProcessor(quality, sampleRate);
        setParameter(*processor, "input", 24.0f);
        const auto toneSamples = static_cast<int>(3.0 * sampleRate);
        const auto tailSamples = static_cast<int>(processor->getTailLengthSeconds() * sampleRate);
        const auto endSamples = toneSamples + tailSamples + static_cast<int>(0.5 * sampleRate);
        juce::MidiBuffer midi;
        float peakPastTail = 0.0f;
        for (int position = 0; position < endSamples; position += blockSize) {
            juce::AudioBuffer<float> block(2, blockSize);
            for (int sample = 0; sample < blockSize; ++sample) {
                const auto index = position + sample;
                const auto value = index < toneSamples
                    ? 0.98f * static_cast<float>(std::sin(2.0 * M_PI * 40.0 * index / sampleRate))
                    : 0.0f;
                block.setSample(0, sample, value);
                block.setSample(1, sample, value);
            }
            processor->processBlock(block, midi);
            if (position >= toneSamples + tailSamples)
                peakPastTail = juce::jmax(peakPastTail, block.getMagnitude(0, blockSize));
        }
        require(peakPastTail < 1.0e-5f, "output is still above -100 dBFS past the reported tail");
    }
}

// Renders a sine through a processor and returns the left output. change()
// runs before every block so a test can automate parameters by time.
template <typename Change>
std::vector<float> renderSine(juce::AudioProcessor& processor, double sampleRate, double frequencyHz,
                              float amplitude, double seconds, Change change) {
    constexpr int blockSize = 128;
    const auto blocks = static_cast<int>(seconds * sampleRate / blockSize);
    std::vector<float> output(static_cast<std::size_t>(blocks * blockSize));
    juce::MidiBuffer midi;
    for (int blockIndex = 0; blockIndex < blocks; ++blockIndex) {
        change(blockIndex * blockSize);
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto n = static_cast<double>(blockIndex * blockSize + sample);
            const auto value = amplitude * static_cast<float>(std::sin(2.0 * M_PI * frequencyHz * n / sampleRate));
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        processor.processBlock(block, midi);
        std::copy(block.getReadPointer(0), block.getReadPointer(0) + blockSize,
                  output.begin() + blockIndex * blockSize);
    }
    return output;
}

double rmsOf(const std::vector<float>& signal, std::size_t first, std::size_t count) {
    double energy = 0.0;
    for (std::size_t index = first; index < first + count; ++index)
        energy += static_cast<double>(signal[index]) * signal[index];
    return std::sqrt(energy / static_cast<double>(count));
}

// A freshly primed quality path used to start its envelopes and auto gain
// from zero and entered up to +7.8 dB hot for two seconds; the equal-power
// fade added +3 dB on top. The switched output must track a steady path.
void testQualitySwitchKeepsTheLevel() {
    const auto make = [](int quality) {
        std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
        setParameter(*processor, "yin", 1.0f);
        setParameter(*processor, "yang", 1.0f);
        setParameter(*processor, "mix", 1.0f);
        setParameter(*processor, "autoGain", 1.0f);
        setParameter(*processor, "input", 12.0f);
        setParameter(*processor, "quality", static_cast<float>(quality));
        processor->prepareToPlay(48000.0, 128);
        return processor;
    };
    constexpr int switchAt = 563 * 128; // ~1.5 s, on a block boundary so the switch happens
    auto switched = make(1);
    auto steady = make(2);
    const auto output = renderSine(*switched, 48000.0, 200.0, 0.25f, 1.8,
                                   [&](int sample) { if (sample == switchAt) setParameter(*switched, "quality", 2.0f); });
    const auto reference = renderSine(*steady, 48000.0, 200.0, 0.25f, 1.8, [](int) {});
    for (const auto [first, count] : { std::pair<int, int> { switchAt, 720 }, std::pair<int, int> { switchAt + 2400, 4800 } }) {
        const auto db = 20.0 * std::log10(rmsOf(output, static_cast<std::size_t>(first), static_cast<std::size_t>(count))
                                          / rmsOf(reference, static_cast<std::size_t>(first), static_cast<std::size_t>(count)));
        require(std::abs(db) < 0.5, "a quality switch changed the output level");
    }
}

// Both macros reaching exactly zero used to stop the harmonic path at once,
// freezing its filters and cutting the residual as a step (and restarting it
// as one). Automating a macro to zero and back must stay as smooth as steady play.
void testMacroToZeroAndBackIsClickFree() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 0.0f);
    setParameter(*processor, "yang", 1.0f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "input", 12.0f);
    setParameter(*processor, "quality", 1.0f);
    processor->prepareToPlay(48000.0, 128);
    const auto output = renderSine(*processor, 48000.0, 100.0, 0.25f, 1.5, [&](int sample) {
        if (sample == 24064) setParameter(*processor, "yang", 0.0f);
        if (sample == 48128) setParameter(*processor, "yang", 1.0f);
    });
    const auto curvature = [&](std::size_t first, std::size_t last) {
        float worst = 0.0f;
        for (std::size_t n = first; n < last; ++n)
            worst = juce::jmax(worst, std::abs(output[n] - 2.0f * output[n - 1] + output[n - 2]));
        return worst;
    };
    const auto steady = curvature(9600, 21600);
    require(curvature(24064, 36000) < steady * 3.0f, "turning the last macro off produced a step");
    require(curvature(48128, 60000) < steady * 3.0f, "turning a macro back on produced a step");
}

// The oversampler round trip is fractional (46.5 / 50.75 samples); only its
// integer part used to be compensated, so the processed path ran up to half a
// sample early against the latency the host compensates for.
void testProcessedPathMatchesReportedLatency() {
    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0 }) {
        for (int quality = 0; quality < 3; ++quality) {
            std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
            setParameter(*processor, "yin", 0.0f);
            setParameter(*processor, "yang", 0.0f);
            setParameter(*processor, "mix", 1.0f);
            setParameter(*processor, "autoGain", 0.0f);
            setParameter(*processor, "quality", static_cast<float>(quality));
            processor->prepareToPlay(sampleRate, 128);
            constexpr double period = 48.0;
            const auto output = renderSine(*processor, sampleRate, sampleRate / period, 0.25f, 0.3, [](int) {});
            // Phase of the output against the input sine over whole periods.
            double re = 0.0, im = 0.0;
            const auto count = static_cast<std::size_t>(period) * 100;
            for (std::size_t n = output.size() - count; n < output.size(); ++n) {
                const auto phase = 2.0 * M_PI * static_cast<double>(n) / period;
                re += output[n] * std::sin(phase);
                im += output[n] * std::cos(phase);
            }
            const auto measured = std::fmod(-std::atan2(im, re) / (2.0 * M_PI) * period + 2.0 * period, period);
            const auto expected = std::fmod(static_cast<double>(processor->getLatencySamples()), period);
            const auto error = std::remainder(measured - expected, period);
            require(std::abs(error) < 0.02, "processed path delay differs from the reported latency");
        }
    }
}

void testQualityTransitionGainsSumToUnity() {
    // The two quality paths are correlated copies of one program, so the fade
    // must keep amplitude (not power) constant.
    for (const auto fraction : { 0.0f, 0.25f, 0.5f, 0.9f, 1.0f }) {
        const auto [from, to] = PluginTestAccess::crossfadeGains(fraction);
        require(std::abs(from + to - 1.0f) < 1.0e-6f, "quality transition gains do not sum to one");
    }
}

void testQualityTransitionPrimingIsBounded() {
    constexpr double sampleRate = 192000.0;
    constexpr int blockSize = 32;
    constexpr int historyBlocks = 128;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 0.75f);
    setParameter(*processor, "yang", 0.65f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", 0.0f);
    processor->prepareToPlay(sampleRate, blockSize);

    juce::MidiBuffer midi;
    for (int blockIndex = 0; blockIndex < historyBlocks; ++blockIndex) {
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto index = blockIndex * blockSize + sample;
            const auto value = 0.2f * std::sin(2.0f * static_cast<float>(M_PI) * 997.0f
                                                * static_cast<float>(index) / static_cast<float>(sampleRate));
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        processor->processBlock(block, midi);
    }

    const auto& beforeState = dynamic_cast<const YinYengAudioProcessor&>(*processor);
    const auto callsBefore = PluginTestAccess::processCalls(beforeState, 2);
    setParameter(*processor, "quality", 2.0f);
    juce::AudioBuffer<float> transitionBlock(2, blockSize);
    transitionBlock.clear();
    processor->processBlock(transitionBlock, midi);

    const auto& afterState = dynamic_cast<const YinYengAudioProcessor&>(*processor);
    const auto callsDuringTransition = PluginTestAccess::processCalls(afterState, 2) - callsBefore;
    require(callsDuringTransition <= 2,
            "quality transition reprocessed unbounded input history on the audio callback");
}

void testQualityModesRemainFiniteAcrossHostMatrices() {
    constexpr double sampleRates[] { 44100.0, 48000.0, 96000.0, 192000.0 };
    constexpr int blockSizes[] { 32, 64, 1024 };

    for (const auto sampleRate : sampleRates) {
        for (const auto blockSize : blockSizes) {
            int reportedLatency = -1;
            for (int quality = 0; quality < 3; ++quality) {
                std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
                setParameter(*processor, "yin", 0.78f);
                setParameter(*processor, "yang", 0.64f);
                setParameter(*processor, "mix", 0.86f);
                setParameter(*processor, "autoGain", 1.0f);
                setParameter(*processor, "quality", static_cast<float>(quality));
                processor->prepareToPlay(sampleRate, blockSize);

                const auto latency = processor->getLatencySamples();
                require(latency > 0, "host matrix quality mode reported no latency");
                if (reportedLatency < 0)
                    reportedLatency = latency;
                else
                    require(latency == reportedLatency,
                            "host matrix quality modes reported unequal latency");

                juce::MidiBuffer midi;
                for (int blockIndex = 0; blockIndex < 4; ++blockIndex) {
                    juce::AudioBuffer<float> block(2, blockSize);
                    for (int sample = 0; sample < blockSize; ++sample) {
                        const auto index = blockIndex * blockSize + sample;
                        const auto phase = 2.0f * static_cast<float>(M_PI) * 997.0f
                            * static_cast<float>(index) / static_cast<float>(sampleRate);
                        block.setSample(0, sample, 0.25f * std::sin(phase));
                        block.setSample(1, sample, 0.18f * std::sin(phase + 0.7f));
                    }
                    processor->processBlock(block, midi);
                    for (int channel = 0; channel < 2; ++channel)
                        for (int sample = 0; sample < blockSize; ++sample)
                            require(std::isfinite(block.getSample(channel, sample)),
                                    "host matrix render produced non-finite audio");
                }
            }
        }
    }
}

void testQualitySwitchingStaysBoundedAtHighHostRate() {
    // Same queued-switch discontinuity bound as the 48 kHz check in
    // testCommercialQualityModesAndQueuedSwitching, at a host rate where
    // every path runs one fewer oversampling stage.
    auto processor = makePreparedQualityProcessor(0, 96000.0);
    float previous = 0.0f;
    float maxStep = 0.0f;
    for (int blockIndex = 0; blockIndex < 24; ++blockIndex) {
        if (blockIndex == 1) setParameter(*processor, "quality", 1.0f);
        if (blockIndex == 2) setParameter(*processor, "quality", 2.0f);
        if (blockIndex == 13) setParameter(*processor, "quality", 0.0f);
        juce::AudioBuffer<float> block(2, 128);
        for (int sample = 0; sample < 128; ++sample) {
            const auto index = blockIndex * 128 + sample;
            const auto value = 0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 1994.0f
                                                * static_cast<float>(index) / 96000.0f);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        juce::MidiBuffer midi;
        processor->processBlock(block, midi);
        for (int sample = 0; sample < 128; ++sample) {
            const auto value = block.getSample(0, sample);
            if (blockIndex != 0 || sample != 0)
                maxStep = std::max(maxStep, std::abs(value - previous));
            previous = value;
        }
    }
    const auto reference = renderStaticQuality(1, 24, 1994.0f, 96000.0);
    float maxSlope = 0.0f;
    for (std::size_t sample = 1; sample < reference.size(); ++sample)
        maxSlope = juce::jmax(maxSlope, std::abs(reference[sample] - reference[sample - 1]));
    require(maxStep < maxSlope * std::sqrt(2.0f) + 0.01f,
            "high-rate queued quality switching exceeded the discontinuity bound");
}

// Renders `totalBlocks` of a sine through the full plug-in path and returns
// the post-warmup peak. Each quality path has its own downsampler FIR, so the
// reconstruction overshoot differs per mode and every mode is exercised.
float renderPluginBoundaryPeak(float amplitude, float mix, float quality) {
    constexpr int blockSize = 512;
    constexpr int totalBlocks = 96;
    constexpr int warmupBlocks = 16;
    constexpr float sampleRate = 48000.0f;
    constexpr float frequencyHz = 375.0f;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    setParameter(*processor, "yin", 0.5f);
    setParameter(*processor, "yang", 0.5f);
    setParameter(*processor, "input", 24.0f);
    setParameter(*processor, "mix", mix);
    setParameter(*processor, "output", 0.0f);
    setParameter(*processor, "autoGain", 0.0f);
    setParameter(*processor, "quality", quality);
    processor->prepareToPlay(sampleRate, blockSize);

    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int blockIndex = 0; blockIndex < totalBlocks; ++blockIndex) {
        juce::AudioBuffer<float> block(2, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto index = blockIndex * blockSize + sample;
            const auto phase = 2.0f * static_cast<float>(M_PI) * frequencyHz
                * static_cast<float>(index) / sampleRate;
            const auto value = amplitude * std::sin(phase);
            block.setSample(0, sample, value);
            block.setSample(1, sample, value);
        }
        processor->processBlock(block, midi);
        if (blockIndex >= warmupBlocks)
            for (int channel = 0; channel < 2; ++channel)
                for (int sample = 0; sample < blockSize; ++sample)
                    peak = juce::jmax(peak, std::abs(block.getSample(channel, sample)));
    }
    return peak;
}

void testPluginBoundaryCeilingContainsDownsamplerOvershoot() {
    for (int quality = 0; quality < 3; ++quality) {
        const auto peak = renderPluginBoundaryPeak(0.8f, 1.0f, static_cast<float>(quality));
        // The boundary knee sits just under 0.98, so an already-ceilinged wet
        // signal (asymptote 0.98) passes through with only its reconstruction
        // overshoot trimmed. A floor of 0.95 fails if the wet branch ever runs
        // through the 0.8 colour knee a second time (that lands near 0.94).
        require(peak > 0.95f, "plugin boundary ceiling suppressed the hot wet signal");
        require(peak <= 0.980001f,
                "downsampler reconstruction exceeded the commercial output ceiling");
    }
}

void testPluginBoundaryCeilingPassesHotDry() {
    for (int quality = 0; quality < 3; ++quality) {
        const auto peak = renderPluginBoundaryPeak(1.0f, 0.0f, static_cast<float>(quality));
        // A full-scale dry at Mix=0 leaves the core DSP at ~0.995 (inside the
        // documented 0.98..1.0 safety band). The boundary ceiling must hand it
        // to the host near 0.98, not compress it through the colour knee again.
        require(peak > 0.95f,
                "plugin boundary ceiling compressed a full-scale dry path");
        require(peak <= 0.980001f,
                "full-scale dry exceeded the commercial output ceiling");
    }
}

void testNonFiniteInputIsContainedBeforeOversampling() {
    constexpr int blockSize = 128;
    for (int quality = 0; quality < 3; ++quality) {
        auto processor = makePreparedQualityProcessor(quality);
        setParameter(*processor, "yin", 1.0f);
        setParameter(*processor, "yang", 1.0f);
        setParameter(*processor, "mix", 1.0f);
        setParameter(*processor, "autoGain", 1.0f);
        juce::MidiBuffer midi;
        for (int blockIndex = 0; blockIndex < 4; ++blockIndex) {
            juce::AudioBuffer<float> block(2, blockSize);
            block.clear();
            if (blockIndex == 0) {
                block.setSample(0, 0, std::numeric_limits<float>::quiet_NaN());
                block.setSample(0, 1, std::numeric_limits<float>::infinity());
                block.setSample(1, 0, -std::numeric_limits<float>::infinity());
            } else {
                for (int sample = 0; sample < blockSize; ++sample) {
                    const auto value = 0.2f * std::sin(
                        2.0f * static_cast<float>(M_PI) * 997.0f
                        * static_cast<float>(blockIndex * blockSize + sample) / 48000.0f);
                    block.setSample(0, sample, value);
                    block.setSample(1, sample, value);
                }
            }
            processor->processBlock(block, midi);
            for (int channel = 0; channel < 2; ++channel)
                for (int sample = 0; sample < blockSize; ++sample)
                    require(std::isfinite(block.getSample(channel, sample)),
                            "non-finite input escaped or poisoned the plug-in oversampling path");
        }
    }
}

void testMonoBusProcessingRemainsFiniteAndAligned() {
    constexpr int blockSize = 64;
    constexpr double sampleRate = 96000.0;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    juce::AudioProcessor::BusesLayout monoLayout;
    monoLayout.inputBuses.add(juce::AudioChannelSet::mono());
    monoLayout.outputBuses.add(juce::AudioChannelSet::mono());
    require(processor->setBusesLayout(monoLayout), "processor rejected its declared mono bus layout");

    setParameter(*processor, "yin", 0.7f);
    setParameter(*processor, "yang", 0.5f);
    setParameter(*processor, "mix", 1.0f);
    setParameter(*processor, "autoGain", 1.0f);
    setParameter(*processor, "quality", 2.0f);
    processor->prepareToPlay(sampleRate, blockSize);

    juce::MidiBuffer midi;
    for (int blockIndex = 0; blockIndex < 8; ++blockIndex) {
        juce::AudioBuffer<float> block(1, blockSize);
        for (int sample = 0; sample < blockSize; ++sample) {
            const auto index = blockIndex * blockSize + sample;
            block.setSample(0, sample, 0.3f * std::sin(2.0f * static_cast<float>(M_PI) * 440.0f
                                                        * static_cast<float>(index)
                                                        / static_cast<float>(sampleRate)));
        }
        processor->processBlock(block, midi);
        for (int sample = 0; sample < blockSize; ++sample)
            require(std::isfinite(block.getSample(0, sample)),
                    "mono processing produced non-finite audio");
    }
    require(processor->getLatencySamples() > 0, "mono processing reported no latency");
}

void testLinkedMacroRoutesYinToBothPaths() {
    constexpr std::size_t samples = 16384;
    const auto yinOnly = renderQuality(1, 997.0f, samples, nullptr, 0.5f, 0.8f, 0.0f, false);
    const auto linked = renderQuality(1, 997.0f, samples, nullptr, 0.5f, 0.8f, 0.0f, true);
    const auto explicitBoth = renderQuality(1, 997.0f, samples, nullptr, 0.5f, 0.8f, 0.8f, false);
    float linkedDiff = 0.0f, explicitDiff = 0.0f;
    for (std::size_t index = 0; index < samples; ++index) {
        linkedDiff = std::max(linkedDiff, std::abs(linked[index] - yinOnly[index]));
        explicitDiff = std::max(explicitDiff, std::abs(linked[index] - explicitBoth[index]));
    }
    require(linkedDiff > 1.0e-3f, "link did not engage the yang path");
    require(explicitDiff < 1.0e-5f, "linked render differs from yin=yang render");
}

void testOversamplingAdaptsStagesToHostRate() {
    // Each doubling of the host rate above 48 kHz drops one oversampling
    // stage, so reported latency (max over quality paths) must shrink.
    // Exact values pin the rounding rule: 88.2 kHz must round (not floor)
    // to one dropped stage, and 44.1 kHz must not drop at all.
    const std::pair<double, int> expected[] {
        { 44100.0, 51 }, { 48000.0, 51 }, { 88200.0, 47 },
        { 96000.0, 47 }, { 176400.0, 35 }, { 192000.0, 35 },
    };
    for (const auto& [sampleRate, expectedLatency] : expected) {
        std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
        processor->prepareToPlay(sampleRate, 128);
        const auto latency = processor->getLatencySamples();
        require(latency > 0, "adaptive oversampling reported no latency");
        require(latency == expectedLatency,
                "adaptive oversampling latency mismatch for the host rate");
    }
}
void testEmptyUserPresetNamesAreRejectedInSaveAndRestore() {
    YinYengAudioProcessor processor;
    processor.saveUserPreset("");
    processor.saveUserPreset("   \t  ");
    require(processor.listUserPresets().isEmpty(), "blank user preset name was stored");

    juce::ValueTree state("PARAMETERS");
    juce::ValueTree presets("PRESETS");
    juce::ValueTree blank("PRESET");
    blank.setProperty("name", "", nullptr);
    juce::ValueTree spaces("PRESET");
    spaces.setProperty("name", "   ", nullptr);
    juce::ValueTree valid("PRESET");
    valid.setProperty("name", " Clean ", nullptr);
    presets.addChild(blank, -1, nullptr);
    presets.addChild(spaces, -1, nullptr);
    presets.addChild(valid, -1, nullptr);
    state.addChild(presets, -1, nullptr);

    juce::MemoryBlock data;
    const auto xml = state.createXml();
    juce::AudioPluginInstance::copyXmlToBinary(*xml, data);
    processor.setStateInformation(data.getData(), static_cast<int>(data.getSize()));

    const auto listed = processor.listUserPresets();
    require(listed.size() == 1 && listed[0] == "Clean",
            "corrupt empty preset names were not stripped on state restore");
}

void testSaveUserPresetClearsFactoryPresetApplied() {
    YinYengAudioProcessor processor;
    processor.setCurrentProgram(2);
    require(processor.isFactoryPresetApplied(), "setup: factory preset should be applied");
    processor.saveUserPreset("Custom");
    require(!processor.isFactoryPresetApplied(),
            "saving a user preset left factoryPresetApplied set");
}

void testHostParameterFormattingAndParsing() {
    YinYengAudioProcessor processor;
    auto& yin = parameterWithId(processor, "yin");
    auto& input = parameterWithId(processor, "input");
    auto& output = parameterWithId(processor, "output");
    require(yin.getText(0.62f, 0) == "62 %", "yin host text formatting mismatch");
    require(std::abs(yin.getValueForText("62 %") - 0.62f) < 1.0e-4f, "yin host text parsing mismatch");
    require(input.getLabel().isEmpty() && output.getLabel().isEmpty(),
            "trim parameters should not duplicate dB label");
    require(input.getText(input.convertTo0to1(3.5f), 0) == "+3.5 dB", "input host text mismatch");
    require(output.getText(output.convertTo0to1(-0.001f), 0) == "0.0 dB", "near-zero output showed sign");
    require(output.getText(output.convertTo0to1(-0.04f), 0) == "0.0 dB", "rounding boundary -0.04 dB showed -0.0");
    require(std::abs(input.convertFrom0to1(input.getValueForText("-6.5 dB")) - (-6.5f)) < 1.0e-2f,
            "input host text parsing mismatch");
    require(std::abs(input.convertFrom0to1(input.getValueForText("+99")) - 24.0f) < 1.0e-2f,
            "input host text clamp mismatch");
}

void testUndoRedoTransactionsAndStateClear() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    require(!processor.canUndo() && !processor.canRedo(), "fresh processor has undo history");
    processor.setCurrentProgram(1);
    const auto bodyYin = parameterWithId(processor, "yin").convertFrom0to1(parameterWithId(processor, "yin").getValue());
    require(bodyYin > 0.5f && processor.canUndo(), "preset recall did not record an undo transaction");
    processor.performUndo();
    const auto undoneYin = parameterWithId(processor, "yin").convertFrom0to1(parameterWithId(processor, "yin").getValue());
    require(std::abs(undoneYin) < 1.0e-4f && processor.canRedo(), "undo did not revert preset recall");
    processor.performRedo();
    const auto redoneYin = parameterWithId(processor, "yin").convertFrom0to1(parameterWithId(processor, "yin").getValue());
    require(std::abs(redoneYin - bodyYin) < 1.0e-4f, "redo did not re-apply preset recall");

    // Undoing an A/B switch restores both parameters and the active slot indicator.
    processor.toggleABSlot();
    require(processor.isSlotBActive(), "setup: toggleABSlot did not switch to B");
    processor.performUndo();
    require(!processor.isSlotBActive(), "undo of A/B switch did not restore slot A");

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    require(!processor.canUndo() && !processor.canRedo(), "state restore did not clear undo history");
}

void testABCompareToggleCopyAndStateRoundTrip() {
    YinYengAudioProcessor processor;
    setParameter(processor, "yin", 0.72f);
    setParameter(processor, "yang", 0.14f);
    setParameter(processor, "bypass", 1.0f);
    require(!processor.isSlotBActive(), "processor did not start on slot A");

    // First toggle copies A -> B so B never jumps to defaults unexpectedly.
    processor.toggleABSlot();
    require(processor.isSlotBActive(), "toggleABSlot did not enter slot B");
    require(std::abs(parameterWithId(processor, "yin").convertFrom0to1(parameterWithId(processor, "yin").getValue()) - 0.72f) < 1.0e-3f,
            "first switch to slot B did not seed from slot A");

    setParameter(processor, "yin", 0.21f);
    setParameter(processor, "bypass", 0.0f);
    processor.toggleABSlot();
    require(!processor.isSlotBActive(), "second toggleABSlot did not return to slot A");
    require(std::abs(parameterWithId(processor, "yin").convertFrom0to1(parameterWithId(processor, "yin").getValue()) - 0.72f) < 1.0e-3f,
            "slot A did not restore its Yin value");
    require(parameterWithId(processor, "bypass").getValue() < 0.5f, "A/B toggle overwrote host bypass");

    juce::MemoryBlock data;
    processor.getStateInformation(data);
    YinYengAudioProcessor restored;
    restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    restored.toggleABSlot();
    require(restored.isSlotBActive(), "restored state did not switch to slot B");
    require(std::abs(parameterWithId(restored, "yin").convertFrom0to1(parameterWithId(restored, "yin").getValue()) - 0.21f) < 1.0e-3f,
            "restored slot B lost its saved Yin value");

    restored.copyActiveSlotToOther();
    restored.toggleABSlot();
    require(std::abs(parameterWithId(restored, "yin").convertFrom0to1(parameterWithId(restored, "yin").getValue()) - 0.21f) < 1.0e-3f,
            "copyActiveSlotToOther did not overwrite slot A");
}

void testEditorSizePersistsAndClampsInState() {
    YinYengAudioProcessor processor;
    processor.setSavedEditorSize(1040, 680);
    require(processor.getSavedEditorSize() == juce::Point<int>(1040, 680), "saved editor size mismatch");
    processor.setSavedEditorSize(5000, 100);
    require(processor.getSavedEditorSize() == juce::Point<int>(YinYengAudioProcessor::kMaxEditorWidth,
                                                               YinYengAudioProcessor::kMinEditorHeight),
            "saved editor size did not clamp");

    processor.setSavedEditorSize(990, 650);
    juce::MemoryBlock data;
    processor.getStateInformation(data);
    YinYengAudioProcessor restored;
    restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    require(restored.getSavedEditorSize() == juce::Point<int>(990, 650), "editor size did not persist across state");
}

void testDiskUserPresetsPersistAcrossInstancesAndDeleteSafely() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-test-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    {
        YinYengAudioProcessor first;
        first.setUserPresetDirectory(tempDir);
        setParameter(first, "yin", 0.55f);
        first.saveUserPreset("Vox/Warm..1");
        setParameter(first, "yin", 0.15f);
        first.saveUserPreset("vox/warm..1");

        // Second fresh instance reads both case-distinct presets from disk without session state.
        YinYengAudioProcessor second;
        second.setUserPresetDirectory(tempDir);
        const auto names = second.listUserPresets();
        require(names.contains("Vox/Warm..1") && names.contains("vox/warm..1"),
                "disk presets did not survive case/path sanitization across instances");
        require(second.loadUserPreset("Vox/Warm..1"), "could not load disk preset");
        require(std::abs(parameterWithId(second, "yin").convertFrom0to1(parameterWithId(second, "yin").getValue()) - 0.55f) < 1.0e-3f,
                "disk preset recalled wrong Yin value");

        require(second.deleteUserPreset("Vox/Warm..1"), "deleteUserPreset failed");
        require(!second.listUserPresets().contains("Vox/Warm..1"), "deleted preset still listed");
        require(second.listUserPresets().contains("vox/warm..1"), "deleting one case removed the other");
    }
    tempDir.deleteRecursively();
}

void testSingleParameterUndoAndRestoreDuringGesture() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    processor.beginUndoGesture("yin");
    setParameter(processor, "yin", 0.4f);
    processor.endUndoGesture();
    setParameter(processor, "analogFinish", 1.0f);
    processor.performUndo();
    require(std::abs(parameterWithId(processor, "yin").getValue()) < 1.0e-4f,
            "undoing one parameter did not restore its prior value");
    require(parameterWithId(processor, "analogFinish").getValue() > 0.5f,
            "undoing YIN also cleared ANALOG");

    YinYengAudioProcessor restoredSource;
    setParameter(restoredSource, "yin", 0.8f);
    juce::MemoryBlock state;
    restoredSource.getStateInformation(state);
    processor.beginUndoGesture("yin");
    setParameter(processor, "yin", 0.25f);
    std::thread restore([&] {
        processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    });
    restore.join();
    processor.endUndoGesture();
    require(!processor.canUndo(), "state restore left an in-flight gesture in undo history");
    processor.performUndo();
    require(std::abs(parameterWithId(processor, "yin").getValue() - 0.8f) < 1.0e-4f,
            "undo after state restore brought back an old value");
}

void testFailedPresetWritePreservesExistingFileAndSession() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-write-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    {
        YinYengAudioProcessor writer;
        writer.setUserPresetDirectory(tempDir);
        setParameter(writer, "yin", 0.72f);
        require(writer.saveUserPreset("ShortWrite"), "setup: preset save failed");
        const auto files = tempDir.findChildFiles(juce::File::findFiles, false, "*.yypreset");
        require(files.size() == 1, "setup: saved preset file missing");
        const auto target = files[0];
        const auto original = target.loadFileAsString();
        setParameter(writer, "yin", 0.14f);

#ifndef _WIN32
        struct rlimit previousLimit {};
        require(getrlimit(RLIMIT_FSIZE, &previousLimit) == 0, "could not read test file limit");
        auto shortLimit = previousLimit;
        shortLimit.rlim_cur = 64;
        const auto previousAction = std::signal(SIGXFSZ, SIG_IGN);
        require(setrlimit(RLIMIT_FSIZE, &shortLimit) == 0, "could not set test file limit");
        const auto savedUnderLimit = writer.saveUserPreset("ShortWrite");
        const auto restoreResult = setrlimit(RLIMIT_FSIZE, &previousLimit);
        const auto oldAction = std::signal(SIGXFSZ, previousAction);
        require(restoreResult == 0 && oldAction != SIG_ERR, "could not restore test file limit");
        require(!savedUnderLimit, "short write reported a successful save");
        require(target.loadFileAsString() == original, "failed overwrite changed the existing preset file");
#endif

        require(writer.listUserPresets().contains("ShortWrite")
                    && writer.loadUserPreset("ShortWrite"),
                "failed overwrite removed the session preset");
        require(std::abs(parameterWithId(writer, "yin").convertFrom0to1(
                             parameterWithId(writer, "yin").getValue())) >= 0.7f,
                "failed overwrite replaced the session preset");
        YinYengAudioProcessor reader;
        reader.setUserPresetDirectory(tempDir);
        require(reader.loadUserPreset("ShortWrite")
                    && std::abs(parameterWithId(reader, "yin").convertFrom0to1(
                                    parameterWithId(reader, "yin").getValue())) >= 0.7f,
                "failed overwrite corrupted the loadable preset");
    }
    tempDir.deleteRecursively();

    const auto blockedDir = tempDir;
    require(blockedDir.createDirectory().wasOk(), "setup: blocked dir failed");
    const auto blockingFile = blockedDir.getChildFile("blocked");
    require(blockingFile.replaceWithText("file"), "setup: blocking file failed");
    YinYengAudioProcessor blocked;
    blocked.setUserPresetDirectory(blockingFile);
    require(!blocked.saveUserPreset("CannotSave"), "save succeeded under a file path");
    require(!blocked.listUserPresets().contains("CannotSave"), "failed save changed session list");
    blockedDir.deleteRecursively();
}

void testSessionPresetWinsOverStaleDiskCopy() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-precedence-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    {
        YinYengAudioProcessor diskWriter;
        diskWriter.setUserPresetDirectory(tempDir);
        setParameter(diskWriter, "yin", 0.14f);
        require(diskWriter.saveUserPreset("Mine"), "setup: disk preset save failed");

        YinYengAudioProcessor source;
        setParameter(source, "yin", 0.72f);
        require(source.saveUserPreset("Mine"), "setup: session preset save failed");
        juce::MemoryBlock state;
        source.getStateInformation(state);

        source.setUserPresetDirectory(tempDir);
        source.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        setParameter(source, "yin", 0.9f);
        require(source.loadUserPreset("Mine"), "could not load colliding preset");
        require(std::abs(parameterWithId(source, "yin").convertFrom0to1(
                             parameterWithId(source, "yin").getValue()) - 0.72f) < 1.0e-4f,
                "stale disk preset replaced the preset embedded in the session");
    }
    tempDir.deleteRecursively();
}

void testAudioThreadProgramChangeDoesNotReviveOldUserSelection() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    require(processor.saveUserPreset("Old Selection", true), "setup: user preset save failed");
    require(processor.getSelectedUserPresetName() == "Old Selection", "setup: user selection missing");
    std::thread program([&] { processor.setCurrentProgram(2); });
    program.join();
    require(processor.getSelectedUserPresetName().isEmpty(), "factory program kept old user selection");
    processor.toggleABSlot();
    require(!processor.isFactoryPresetApplied() && processor.getSelectedUserPresetName().isEmpty(),
            "A/B toggle revived the stale user preset selection");
}

void testUserPresetSelectionRoundTripsAndUnrelatedRestoreClearsIt() {
    YinYengAudioProcessor source;
    require(source.saveUserPreset("Session User", true), "setup: user preset save failed");
    juce::MemoryBlock selectedState;
    source.getStateInformation(selectedState);
    YinYengAudioProcessor restored;
    restored.setStateInformation(selectedState.getData(), static_cast<int>(selectedState.getSize()));
    require(restored.getSelectedUserPresetName() == "Session User",
            "state round trip lost the selected user preset");

    YinYengAudioProcessor unrelated;
    setParameter(unrelated, "yin", 0.9f);
    juce::MemoryBlock unrelatedState;
    unrelated.getStateInformation(unrelatedState);
    restored.setStateInformation(unrelatedState.getData(), static_cast<int>(unrelatedState.getSize()));
    require(restored.getSelectedUserPresetName().isEmpty(),
            "unrelated state restore kept the previous user preset selection");
}

void testResetParametersToDefaultPreservesBypass() {
    YinYengAudioProcessor processor;
    setParameter(processor, "yin", 0.8f);
    setParameter(processor, "yang", 0.6f);
    setParameter(processor, "bypass", 1.0f);
    processor.setCurrentProgram(3);
    processor.resetParametersToDefault();
    require(!processor.isFactoryPresetApplied(), "reset left factoryPresetApplied set");
    require(std::abs(parameterWithId(processor, "yin").getValue()) < 1.0e-4f, "reset did not zero yin");
    require(std::abs(parameterWithId(processor, "yang").getValue()) < 1.0e-4f, "reset did not zero yang");
    require(parameterWithId(processor, "bypass").getValue() >= 0.5f, "reset cleared host bypass");
}

void testFailedDiskDeletePreservesEmbeddedSessionPreset() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-delete-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    require(tempDir.createDirectory().wasOk(), "setup: failed delete test directory failed");
    YinYengAudioProcessor processor;
    require(processor.saveUserPreset("Session Copy", true), "setup: session preset save failed");
    setParameter(processor, "yin", 0.8f);
    require(processor.saveUserPreset("Session Only", true), "setup: session-only preset save failed");
    require(processor.deleteUserPreset("Session Only") && processor.getSelectedUserPresetName().isEmpty(),
            "session-only preset did not delete cleanly");
    require(processor.saveUserPreset("Session Only"), "setup: unselected session-only preset save failed");
    require(processor.deleteUserPreset("Session Only"), "unselected session-only preset did not delete cleanly");
    require(processor.deleteUserPreset("Session Copy") && processor.listUserPresets().isEmpty(),
            "preset did not delete cleanly with an empty disk directory");

    setParameter(processor, "yin", 0.8f);
    require(processor.saveUserPreset("Session Copy", true), "setup: embedded session preset save failed");
    YinYengAudioProcessor::ParameterSnapshot embeddedSnapshot;
    require(processor.readUserPresetSnapshot("Session Copy", embeddedSnapshot)
                && std::abs(embeddedSnapshot.values[0] - 0.8f) < 1.0e-4f,
            "setup: embedded snapshot missing or changed");
    YinYengAudioProcessor diskWriter;
    diskWriter.setUserPresetDirectory(tempDir);
    setParameter(diskWriter, "yin", 0.14f);
    require(diskWriter.saveUserPreset("Session Copy"), "setup: disk preset save failed");
    processor.setUserPresetDirectory(tempDir);
    const auto beforeGeneration = processor.getUserPresetListGeneration();
#ifndef _WIN32
    require(tempDir.setReadOnly(true), "setup: could not make preset directory read-only");
    const auto deleted = processor.deleteUserPreset("Session Copy");
    const auto permissionsRestored = tempDir.setReadOnly(false);
    require(permissionsRestored, "setup: could not restore preset directory permissions");
    require(!deleted, "failed disk delete reported success");
    require(processor.getSelectedUserPresetName() == "Session Copy",
            "failed disk delete cleared the selected user preset");
    require(processor.getUserPresetListGeneration() == beforeGeneration,
            "failed disk delete changed the user preset generation");
    require(processor.listUserPresets().contains("Session Copy"), "failed disk delete changed the preset list");
    require(processor.readUserPresetSnapshot("Session Copy", embeddedSnapshot)
                && std::abs(embeddedSnapshot.values[0] - 0.8f) < 1.0e-4f,
            "failed disk delete lost the embedded preset value");
    require(processor.loadUserPreset("Session Copy")
                && std::abs(parameterWithId(processor, "yin").getValue() - 0.8f) < 1.0e-4f,
            "failed disk delete fell back to the stale disk preset value");
#endif
    tempDir.deleteRecursively();
}

std::size_t parameterIndex(std::string_view id) {
    return static_cast<std::size_t>(std::find(yinyeng::params::kAll.begin(), yinyeng::params::kAll.end(), id)
        - yinyeng::params::kAll.begin());
}

void testReadUserPresetSnapshotSeparatesDiskParsingFromLiveValues() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-snapshot-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    YinYengAudioProcessor writer;
    writer.setUserPresetDirectory(tempDir);
    setParameter(writer, "yin", 0.37f);
    setParameter(writer, "quality", 2.0f);
    require(writer.saveUserPreset("Disk Snapshot"), "setup: snapshot preset save failed");
    YinYengAudioProcessor reader;
    reader.setUserPresetDirectory(tempDir);
    setParameter(reader, "yin", 0.93f);
    YinYengAudioProcessor::ParameterSnapshot snapshot;
    require(reader.readUserPresetSnapshot("Disk Snapshot", snapshot) && snapshot.valid,
            "could not read disk user preset snapshot");
    const auto yinIndex = parameterIndex("yin");
    const auto qualityIndex = parameterIndex("quality");
    require(yinIndex < yinyeng::params::kAll.size() && qualityIndex < yinyeng::params::kAll.size()
                && std::abs(snapshot.values[yinIndex] - 0.37f) < 1.0e-4f
                && std::abs(snapshot.values[qualityIndex] - 2.0f) < 1.0e-4f,
            "snapshot did not use the stored preset values");
    setParameter(reader, "yin", 0.55f);
    setParameter(reader, "quality", 0.0f);
    require(reader.saveUserPreset("Session Snapshot", true) &&
            reader.readUserPresetSnapshot("Session Snapshot", snapshot)
                && std::abs(snapshot.values[yinIndex] - 0.55f) < 1.0e-4f,
            "snapshot did not prefer the embedded session preset");
    setParameter(reader, "yin", 0.95f);
    require(reader.readUserPresetSnapshot("Session Snapshot", snapshot)
                && std::abs(snapshot.values[yinIndex] - 0.55f) < 1.0e-4f,
            "snapshot followed live edits instead of the stored session values");
    require(!reader.readUserPresetSnapshot("Missing", snapshot), "missing preset produced a snapshot");
    tempDir.deleteRecursively();
}

void testAtomicPresetTempIsHiddenOutsidePresetListing() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-temp-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    require(tempDir.createDirectory().wasOk(), "setup: temp preset test directory failed");
    YinYengAudioProcessor writer;
    YinYengAudioProcessor reader;
    writer.setUserPresetDirectory(tempDir);
    reader.setUserPresetDirectory(tempDir);
    setParameter(writer, "yin", 0.72f);
    require(writer.saveUserPreset("Staged"), "setup: staged preset save failed");
    const auto targetFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.yypreset");
    require(targetFiles.size() == 1, "setup: could not locate the staged preset");
    const auto target = targetFiles[0];
    require(target.deleteFile() && target.createDirectory().wasOk()
                && target.getChildFile("keep").replaceWithText("keep"),
            "setup: could not block the exact preset path with a non-empty directory");
    bool observedHidden = false;
    bool observedLiveTemp = false;
    auto save = [&] {
        return writer.saveUserPreset("Staged");
    };
    auto worker = std::async(std::launch::async, save);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (tempDir.findChildFiles(juce::File::findFiles, true, ".*.tmp").size() == 1) {
            observedLiveTemp = true;
            observedHidden = tempDir.findChildFiles(juce::File::findFiles, false, "*.yypreset").isEmpty()
                && reader.listUserPresets().isEmpty() && !reader.loadUserPreset("Staged");
        }
        if (worker.wait_for(std::chrono::milliseconds(5)) == std::future_status::ready)
            break;
    }
    const auto saveResult = worker.get();
    require(observedLiveTemp, "setup: save finished before the temp file could be observed");
    require(observedHidden, "live temp file was exposed as a preset during failed-save retry");
    require(!saveResult, "failed exact-path overwrite reported success");
    require(tempDir.findChildFiles(juce::File::findFiles, false, ".*.tmp").isEmpty(),
            "failed preset overwrite left a temp file behind");
    require(tempDir.findChildFiles(juce::File::findFiles, true, "*.tmp").isEmpty(),
            "failed overwrite left a temp file behind");
    tempDir.deleteRecursively();
}

void testToggleABSlotClearsUserPresetSelection() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    YinYengAudioProcessor processor;
    require(processor.saveUserPreset("Slot Source", true) && processor.getSelectedUserPresetName() == "Slot Source",
            "setup: user preset was not selected");
    processor.toggleABSlot();
    require(processor.isSlotBActive() && !processor.isFactoryPresetApplied()
                && processor.getSelectedUserPresetName().isEmpty(),
            "switching A/B kept the previous slot's user preset selection");
}

void testRestoredUserSelectionChecksEmbeddedThenDiskPresets() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-preset-restore-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.deleteRecursively();
    YinYengAudioProcessor diskWriter;
    diskWriter.setUserPresetDirectory(tempDir);
    setParameter(diskWriter, "yin", 0.85f);
    require(diskWriter.saveUserPreset("Disk Only"), "setup: disk-only preset save failed");
    YinYengAudioProcessor processor;
    processor.setUserPresetDirectory(tempDir);
    juce::ValueTree validState("PARAMETERS");
    validState.setProperty("selectedUserPresetName", "Embedded", nullptr);
    validState.setProperty("factoryPresetApplied", false, nullptr);

    struct SelectionCase { const char* name; const char* expected; };
    for (const auto& [name, expected] : std::vector<SelectionCase> {
             { "Embedded", "Embedded" }, { "Disk Only", "Disk Only" }, { "Missing", "" } }) {
        auto state = validState.createCopy();
        state.setProperty("selectedUserPresetName", name, nullptr);
        juce::ValueTree presets("PRESETS");
        if (std::string_view(name) == "Embedded") {
            juce::ValueTree copy("PRESET");
            copy.setProperty("name", name, nullptr);
            presets.addChild(copy, -1, nullptr);
        }
        state.removeChild(state.getChildWithName("PRESETS"), nullptr);
        state.addChild(presets, -1, nullptr);
        const auto stateXml = state.createXml();
        require(stateXml != nullptr, "setup: restored state XML missing");
        juce::MemoryBlock stateData;
        juce::AudioPluginInstance::copyXmlToBinary(*stateXml, stateData);
        processor.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
        require(processor.getSelectedUserPresetName() == expected,
                "state restore did not validate embedded/disk-only user preset selection");
    }
    {
        auto state = validState.createCopy();
        state.setProperty("selectedUserPresetName", "Disk Only", nullptr);
        juce::ValueTree presets("PRESETS");
        juce::ValueTree copy("PRESET");
        copy.setProperty("name", "Disk Only", nullptr);
        copy.setProperty("yin", 0.45f, nullptr);
        presets.addChild(copy, -1, nullptr);
        state.removeChild(state.getChildWithName("PRESETS"), nullptr);
        state.addChild(presets, -1, nullptr);
        const auto stateXml = state.createXml();
        require(stateXml != nullptr, "setup: restored state XML missing");
        juce::MemoryBlock stateData;
        juce::AudioPluginInstance::copyXmlToBinary(*stateXml, stateData);
        YinYengAudioProcessor embeddedReader;
        embeddedReader.setUserPresetDirectory({});
        embeddedReader.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
        require(embeddedReader.getSelectedUserPresetName() == "Disk Only",
                "selected user preset embedded in the restored session was not kept without disk");
    }
    tempDir.deleteRecursively();
}
}

int main() {
#ifdef _WIN32
    _putenv_s("YINYENG_USER_PRESET_DIR", "none");
#else
    setenv("YINYENG_USER_PRESET_DIR", "none", 1);
#endif
    testExactPublicHostParameterIds();
    testNativeHostBypassUsesPublicBypassParameter();
    testForeignStateIsRejected();
    testFactoryProgramApi();
    testStateRoundTripPreservesAllPublicParametersAndPresetTree();
    testMetersExposeFiniteSnapshots();
    testResetClearsPreparedAudioAndTransitionState();
    testBypassIsLatencyAlignedAndSoft();
    testCorrelatedBypassRampPreservesUnity();
    testUserPresetSurvivesStateRoundTrip();
    testUserPresetRecallPreservesAnalogFinish();
    testUserPresetRecallPreservesLink();
    testMissingUserPresetParameterUsesItsDefault();
    testFactoryPresetDisengagesLink();
    testBoolDecisionBoundarySurvivesRestoreOverFuzzedValue();
    testFractionalChoiceStateIsSnappedToLegalValue();
    testBoolParametersSnapFractionalHostValues();
    testCorruptStateValuesAreSanitized();
    testMeterDecayIsBlockSizeIndependent();
    testCommercialQualityModesAndQueuedSwitching();
    testQueuedQualityCompletionAndCancellation();
    testRapidQualityReversal();
    testLargeBlocksAreProcessedInPreparedSizeChunks();
    testEcoDoesNotContinuouslyRunHigherQualityPaths();
    testQualityTransitionGainsSumToUnity();
    testQualityTransitionPrimingIsBounded();
    testQualityModesRemainFiniteAcrossHostMatrices();
    testPluginBoundaryCeilingContainsDownsamplerOvershoot();
    testPluginBoundaryCeilingPassesHotDry();
    testNonFiniteInputIsContainedBeforeOversampling();
    testMonoBusProcessingRemainsFiniteAndAligned();
    testLinkedMacroRoutesYinToBothPaths();
    testOversamplingAdaptsStagesToHostRate();
    testQualitySwitchingStaysBoundedAtHighHostRate();
    testLongSilenceSkipsDspAndResumes();
    testReportedTailCoversTheDecay();
    testQualitySwitchKeepsTheLevel();
    testMacroToZeroAndBackIsClickFree();
    testProcessedPathMatchesReportedLatency();
    testNonMessageThreadProgramChangeUpdatesDspAndDefersHostSync();
    testStateSaveFromNonMessageThreadCapturesDeferredPresetValues();
    testAudioThreadProgramChangeDoesNotAllocate();
    testUserPresetRecallDoesNotRestoreBypass();
    testFactoryPresetAppliedFlagFollowsRecallAndState();
    testUserPresetListGenerationBumpsOnSaveAndRestore();
    testEmptyUserPresetNamesAreRejectedInSaveAndRestore();
    testSaveUserPresetClearsFactoryPresetApplied();
    testHostParameterFormattingAndParsing();
    testUndoRedoTransactionsAndStateClear();
    testABCompareToggleCopyAndStateRoundTrip();
    testEditorSizePersistsAndClampsInState();
    testDiskUserPresetsPersistAcrossInstancesAndDeleteSafely();
    testSingleParameterUndoAndRestoreDuringGesture();
    testFailedPresetWritePreservesExistingFileAndSession();
    testSessionPresetWinsOverStaleDiskCopy();
    testAudioThreadProgramChangeDoesNotReviveOldUserSelection();
    testUserPresetSelectionRoundTripsAndUnrelatedRestoreClearsIt();
    testResetParametersToDefaultPreservesBypass();
    testFailedDiskDeletePreservesEmbeddedSessionPreset();
    testReadUserPresetSnapshotSeparatesDiskParsingFromLiveValues();
    testAtomicPresetTempIsHiddenOutsidePresetListing();
    testToggleABSlotClearsUserPresetSelection();
    testRestoredUserSelectionChecksEmbeddedThenDiskPresets();
    std::cout << "PASS: plugin public contract\n";
    return EXIT_SUCCESS;
}
