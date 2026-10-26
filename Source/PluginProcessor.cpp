#include "PluginProcessor.h"

#include <cmath>

namespace {
float getParam(const juce::AudioProcessorValueTreeState& state, const char* id) {
    if (const auto* value = state.getRawParameterValue(id))
        return value->load();
    return 0.0f;
}
}

YinYengAudioProcessor::QualityPath::QualityPath(std::size_t oversamplingStages, bool useEcoStage0Filter)
    : stages(oversamplingStages), useEcoStage0(useEcoStage0Filter) {}

int YinYengAudioProcessor::activeOversamplingStages(int nominalStages, double sampleRate) noexcept {
    const auto safeRate = sampleRate > 0.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;
    const int shift = juce::jmax(0, juce::roundToInt(std::log2(juce::jmax(1.0, safeRate) / 48000.0)));
    return juce::jlimit(1, 4, nominalStages - shift);
}

void YinYengAudioProcessor::QualityPath::prepare(double sampleRate, int maxBlockSize, int channels) {
    // Drop one oversampling stage per doubling of the host rate above 48 kHz:
    // the internal rate stays near the tier's 48 kHz value, so the DSP sounds
    // the same at 96/192 kHz without paying for a deeper oversample.
    activeStages = static_cast<std::size_t>(
        activeOversamplingStages(static_cast<int>(stages), sampleRate));
    // Eco uses the lighter 51-tap stage-0 bank only after its internal rate
    // has been raised to 4x; the rate change removes nonlinear fold products,
    // while this bank preserves a modest CPU distinction from Normal.
    osL.ecoStage0 = useEcoStage0;
    osR.ecoStage0 = useEcoStage0;
    osL.setStages(static_cast<int>(activeStages));
    osR.setStages(static_cast<int>(activeStages));
    osL.prepare(maxBlockSize);
    osR.prepare(maxBlockSize);
    latencySamples = static_cast<int>(std::ceil(osL.latencySamples()));

    scratch.setSize(channels, maxBlockSize, false, false, true);
    const int upBlock = maxBlockSize << static_cast<int>(activeStages);
    upL.setSize(1, upBlock, false, false, true);
    upR.setSize(1, upBlock, false, false, true);
    compensationDelay.prepare({ sampleRate, static_cast<juce::uint32>(maxBlockSize),
                                static_cast<juce::uint32>(channels) });
    dsp.prepare(sampleRate * static_cast<double>(1u << activeStages),
                static_cast<std::size_t>(maxBlockSize) * (1u << activeStages),
                sampleRate);
    processCalls = 0;
    reset();
}

void YinYengAudioProcessor::QualityPath::reset() {
    osL.reset();
    osR.reset();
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

    const auto* inL = scratch.getReadPointer(0);
    const auto* inR = channels > 1 ? scratch.getReadPointer(1) : inL;
    auto* upLB = upL.getWritePointer(0);
    auto* upRB = upR.getWritePointer(0);
    osL.up(inL, numSamples, upLB);
    // Right channel always runs (mirrors left on mono) so filter state stays
    // primed across channel-count changes, matching the old JUCE behaviour.
    osR.up(inR, numSamples, upRB);
    dsp.setParameters(values);
    dsp.processStereo(upLB, upRB, numSamples << static_cast<int>(activeStages));
    osL.down(upLB, scratch.getWritePointer(0), numSamples);
    // Discarded on mono; keeps osR's downsample delay line in step with osL.
    osR.down(upRB, channels > 1 ? scratch.getWritePointer(1) : upLB, numSamples);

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
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    parameters.state.addChild(juce::ValueTree("PRESETS"), -1, nullptr);
}

juce::AudioProcessorValueTreeState::ParameterLayout YinYengAudioProcessor::createParameterLayout() {
    using Float = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> result;
    result.push_back(std::make_unique<Float>("yin", "Yin", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>("yang", "Yang", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>("input", "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<Float>("mix", "Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f));
    result.push_back(std::make_unique<Float>("output", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<SnappedAudioParameterBool>("autoGain", "Auto Gain", true));
    result.push_back(std::make_unique<juce::AudioParameterChoice>("quality", "Quality", juce::StringArray { "Eco", "Normal", "High" }, 2));
    result.push_back(std::make_unique<SnappedAudioParameterBool>("analogFinish", "Analog Finish", false));
    result.push_back(std::make_unique<SnappedAudioParameterBool>("bypass", "Bypass", false));
    result.push_back(std::make_unique<SnappedAudioParameterBool>("link", "Link", false));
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

    // Stereo component-tolerance detune: emulate the L/R part spread of a
    // real analogue unit (about 4.5% on the right channel's YANG circuit).
    // The left channel keeps the reference values, so mono renders and the
    // mono bit-identity contract stay untouched.
    for (auto* path : qualityPaths)
        path->dsp.setStereoComponentTolerance(channels > 1 ? 1.045f : 1.0f);

    inputScratch.setSize(channels, blockSize, false, false, true);
    outputScratch.setSize(channels, blockSize, false, false, true);
    transitionScratch.setSize(channels, blockSize, false, false, true);
    qualityWarmupScratch.setSize(channels, blockSize, false, false, true);
    primingScratch.setSize(channels, blockSize, false, false, true);
    bypassScratch.setSize(channels, blockSize, false, false, true);
    bypassDelay.prepare({ sampleRate, static_cast<juce::uint32>(blockSize), static_cast<juce::uint32>(channels) });
    bypassDelay.reset();
    bypassDelay.setDelay(static_cast<float>(maximumLatency));
    // Retain a full warm-up window, not just the last block: a freshly created
    // quality path has to be replayed with real programme before its envelope,
    // calibration and bias followers sit where the outgoing path sits, and the
    // slowest of them needs about 750 ms at 96 kHz.
    inputHistoryCapacity = blockSize + maximumLatency
                         + juce::roundToInt(sampleRate * primingWindowSeconds);
    inputHistory.setSize(channels, inputHistoryCapacity, false, false, true);
    inputHistoryWritePosition = 0;
    inputHistorySize = 0;
    primingReadPosition = 0;
    primingRemaining = 0;
    activeQuality = qualityIndex(getParam(parameters, "quality"));
    transitionFrom = activeQuality;
    transitionTo = activeQuality;
    transitionSamples = juce::jmax(1, juce::roundToInt(sampleRate * 0.015));
    transitionPosition = 0;
    pendingQuality = -1;
    crossfadingQuality = false;
    bypassDryMix = getParam(parameters, "bypass") >= 0.5f ? 1.0f : 0.0f;
    bypassMixStep = 1.0f / static_cast<float>(juce::jmax(1, juce::roundToInt(sampleRate * 0.010)));
    meterDecay = std::exp(-1.0f / static_cast<float>(sampleRate * 0.350));
    inputPeak.store(0.0f, std::memory_order_relaxed);
    outputPeak.store(0.0f, std::memory_order_relaxed);
    autoGainCompensationDb.store(0.0f, std::memory_order_relaxed);
    setLatencySamples(maximumLatency);
}

void YinYengAudioProcessor::releaseResources() {
    for (auto* path : qualityPaths)
        path->reset();
    bypassDelay.reset();
}

void YinYengAudioProcessor::reset() {
    for (auto* path : qualityPaths)
        path->reset();
    bypassDelay.reset();

    inputHistoryWritePosition = 0;
    inputHistorySize = 0;
    primingReadPosition = 0;
    primingRemaining = 0;
    activeQuality = qualityIndex(getParam(parameters, "quality"));
    transitionFrom = activeQuality;
    transitionTo = activeQuality;
    transitionPosition = 0;
    pendingQuality = -1;
    crossfadingQuality = false;
    bypassDryMix = getParam(parameters, "bypass") >= 0.5f ? 1.0f : 0.0f;
    inputPeak.store(0.0f, std::memory_order_relaxed);
    outputPeak.store(0.0f, std::memory_order_relaxed);
    autoGainCompensationDb.store(0.0f, std::memory_order_relaxed);
}

bool YinYengAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& main = layouts.getMainOutputChannelSet();
    return (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo())
        && main == layouts.getMainInputChannelSet();
}

juce::AudioProcessorParameter* YinYengAudioProcessor::getBypassParameter() const {
    return parameters.getParameter("bypass");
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
    // JUCE's oversampling filters run before the core DSP safety guard. Sanitize
    // at the plug-in boundary so NaN/Inf cannot poison a filter, bypass delay,
    // meter, or the history later used to prime a quality transition.
    for (int channel = 0; channel < channels; ++channel) {
        auto* input = inputScratch.getWritePointer(channel);
        for (int sample = 0; sample < samples; ++sample)
            if (!std::isfinite(input[sample]))
                input[sample] = 0.0f;
    }

    auto processedValues = values;
    processedValues.bypass = false;
    const auto requestedQuality = qualityIndex(getParam(parameters, "quality"));
    if (!crossfadingQuality && requestedQuality != activeQuality)
        startQualityTransition(requestedQuality, processedValues);
    else if (crossfadingQuality) {
        if (requestedQuality == transitionTo) {
            pendingQuality = -1;
        } else if (requestedQuality == transitionFrom) {
            // Cancelling a transition has to cancel the warm-up replay too: the
            // path that was being faded in is not used again, and leaving the
            // replay running would keep the fade held at its final fraction for
            // a path nobody asked for.
            cancelPriming();
            std::swap(transitionFrom, transitionTo);
            transitionPosition = transitionSamples - transitionPosition;
            pendingQuality = -1;
        } else {
            // Keep the two currently audible paths running through their
            // completed crossfade. A third request is queued instead
            // of replacing either component mid-transition.
            pendingQuality = requestedQuality;
        }
    }

    const auto fromQuality = crossfadingQuality ? transitionFrom : activeQuality;
    const auto toQuality = crossfadingQuality ? transitionTo : activeQuality;

    qualityPaths[static_cast<std::size_t>(fromQuality)]->process(inputScratch, outputScratch, samples, channels, processedValues);
    if (crossfadingQuality) {
        qualityPaths[static_cast<std::size_t>(toQuality)]->process(inputScratch, transitionScratch, samples, channels, processedValues);
        auto transitionEndedAt = samples;
        for (int sample = 0; sample < samples; ++sample) {
            // The destination path has to be brought up to date before any of
            // it reaches the output. Its delay lines and envelope followers
            // otherwise still hold audio from before the switch, which is a
            // discontinuity no gain law can hide: measured as a +10.2 dB burst
            // when the fade was allowed to run into the warm-up replay
            // (docs/sound-quality-review/2026-10-27-transition-and-ceiling).
            // outputScratch already holds the outgoing path at unity gain, so
            // skipping the blend here is exactly equalGainCrossfade(0) and the
            // programme keeps flowing; the fade then runs 0 -> 1 in one pass
            // once the replay is finished.
            if (primingRemaining > 0 && primingChannels > 0) {
                transitionPosition = 0;
                continue;
            }
            const auto fraction = static_cast<float>(transitionPosition) / static_cast<float>(transitionSamples);
            // The two quality paths carry the same programme, so their outputs
            // are highly correlated and the summed level is set by the gain sum,
            // not the power sum. Equal-power gains would lift a correlated blend
            // by up to 3 dB at the midpoint (the T9 +3.7 dB tier-switch swell);
            // an equal-gain crossfade holds unit sum, so a matched pair is
            // level-flat through the whole transition.
            const auto [fromGain, toGain] = equalGainCrossfade(fraction);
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
    }

    // The quality path's downsampler is outside the core DSP ceiling and can
    // reconstruct a narrow peak a few percent above the bounded wet signal.
    // Catch that interpolation overshoot before the bypass blend; a true
    // bypass therefore remains a unity dry path, while processed output keeps
    // the same wet-branch ceiling as the standalone DSP.
    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < samples; ++sample)
            outputScratch.setSample(channel, sample,
                                    yinyeng::applyOutputCeiling(outputScratch.getSample(channel, sample)));

    const auto targetBypassMix = values.bypass ? 1.0f : 0.0f;
    for (int sample = 0; sample < samples; ++sample) {
        bypassDryMix += std::copysign(juce::jmin(bypassMixStep, std::abs(targetBypassMix - bypassDryMix)),
                                      targetBypassMix - bypassDryMix);
        if (std::abs(targetBypassMix - bypassDryMix) < 1.0e-5f)
            bypassDryMix = targetBypassMix;
        const auto processedGain = 1.0f - bypassDryMix;
        const auto bypassGain = bypassDryMix;
        for (int channel = 0; channel < channels; ++channel) {
            bypassDelay.pushSample(channel, inputScratch.getSample(channel, sample));
            bypassScratch.setSample(channel, sample, bypassDelay.popSample(channel));
            outputScratch.setSample(channel, sample, outputScratch.getSample(channel, sample) * processedGain
                                                + bypassScratch.getSample(channel, sample) * bypassGain);
        }
    }

    for (int channel = 0; channel < channels; ++channel)
        buffer.copyFrom(channel, bufferOffset, outputScratch, channel, 0, samples);
    updateMeters(inputScratch, outputScratch, samples, channels);
    appendInputHistory(samples, channels);
    continuePriming(processedValues);

    if (!crossfadingQuality && pendingQuality >= 0) {
        const auto nextQuality = pendingQuality;
        pendingQuality = -1;
        startQualityTransition(nextQuality, processedValues);
    }
}

int YinYengAudioProcessor::qualityIndex(float value) noexcept {
    return juce::jlimit(0, 2, juce::roundToInt(value));
}

yinyeng::Parameters YinYengAudioProcessor::currentParameters() const {
    yinyeng::Parameters values;
    values.yin = getParam(parameters, "yin");
    values.yang = getParam(parameters, "yang");
    // Linked mode: yin drives both macros; yang's stored value is untouched
    // so unlinking restores the independent setting.
    if (getParam(parameters, "link") >= 0.5f)
        values.yang = values.yin;
    values.inputDb = getParam(parameters, "input");
    values.mix = getParam(parameters, "mix");
    values.outputDb = getParam(parameters, "output");
    values.autoGain = getParam(parameters, "autoGain") >= 0.5f;
    values.analogFinish = getParam(parameters, "analogFinish") >= 0.5f;
    values.bypass = getParam(parameters, "bypass") >= 0.5f;
    return values;
}

std::pair<float, float> YinYengAudioProcessor::equalGainCrossfade(float fraction) noexcept {
    // Raised-cosine law with unit gain sum: g + (1 - g) == 1 for every sample,
    // so the correlated tier blend is level-transparent, and the zero slope at
    // both ends keeps the switch free of a step.
    const auto clamped = juce::jlimit(0.0f, 1.0f, fraction);
    const auto toGain = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * clamped);
    return { 1.0f - toGain, toGain };
}

void YinYengAudioProcessor::updateMeters(const juce::AudioBuffer<float>& input,
                                         const juce::AudioBuffer<float>& output,
                                         int numSamples, int channels) noexcept {
    float inputBlockPeak = 0.0f;
    float outputBlockPeak = 0.0f;
    for (int channel = 0; channel < channels; ++channel) {
        for (int sample = 0; sample < numSamples; ++sample) {
            inputBlockPeak = juce::jmax(inputBlockPeak, std::abs(input.getSample(channel, sample)));
            outputBlockPeak = juce::jmax(outputBlockPeak, std::abs(output.getSample(channel, sample)));
        }
    }
    const auto decay = std::pow(meterDecay, static_cast<float>(juce::jmax(1, numSamples)));
    inputPeak.store(juce::jmax(inputBlockPeak, inputPeak.load(std::memory_order_relaxed) * decay),
                    std::memory_order_relaxed);
    outputPeak.store(juce::jmax(outputBlockPeak, outputPeak.load(std::memory_order_relaxed) * decay),
                    std::memory_order_relaxed);
    const auto compensation = qualityPaths[static_cast<std::size_t>(activeQuality)]->dsp.getAutoGainCompensationDb();
    autoGainCompensationDb.store(std::isfinite(compensation) ? compensation : 0.0f, std::memory_order_relaxed);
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
    juce::ignoreUnused(path, channels, values);
    // A quality request arrives on the real-time thread, so the whole warm-up
    // window cannot be replayed inside one callback: 96 kHz calls for over a
    // hundred oversampled process calls and would blow the 50 ms watchdog by
    // itself. The work is spread over the callbacks that follow (see
    // continuePriming), and because the fade above is equal-gain, the outgoing
    // path carries the level while the incoming one finishes settling.
    beginPriming(channels);
}

void YinYengAudioProcessor::beginPriming(int channels) {
    // Oldest sample still inside the warm-up window, in circular-buffer order.
    // At the very start of a session the history holds less than a full window,
    // which is all the real programme there is to replay; the fade still runs on
    // the outgoing path, so the partial warm-up is bounded by what the user has
    // actually played.
    const auto window = juce::jmin(inputHistorySize, inputHistoryCapacity);
    primingRemaining = window;
    primingReadPosition = (inputHistoryWritePosition - window + inputHistoryCapacity)
                        % inputHistoryCapacity;
    primingChannels = channels;
    // The replay is spread over callbacks so no single one absorbs the whole
    // window. 16 prepared blocks per callback is the budget: it is small enough
    // that a 128-sample host block never sees more than a bounded multiple of
    // its own work in one callback, and large enough that the 0.25 s window
    // finishes in three callbacks at 48 kHz. Whatever is left spills into the
    // next callback and the output stays on the outgoing path until the replay
    // completes (see the hold in processChunk), so the cost is bounded and the
    // transition stays continuous at the same time; a measured 9-block
    // transition at 48 kHz / 128 samples.
    primingBlocksPerCallback = 16;
}

void YinYengAudioProcessor::cancelPriming() noexcept {
    primingRemaining = 0;
    primingChannels = 0;
}

void YinYengAudioProcessor::continuePriming(const yinyeng::Parameters& values) {
    if (primingRemaining <= 0 || primingChannels <= 0 || inputHistoryCapacity <= 0)
        return;

    for (int block = 0; block < primingBlocksPerCallback && primingRemaining > 0; ++block) {
        const auto samples = juce::jmin(primingRemaining, primingScratch.getNumSamples());
        for (int channel = 0; channel < primingChannels; ++channel)
            for (int sample = 0; sample < samples; ++sample)
                primingScratch.setSample(channel, sample,
                                        inputHistory.getSample(channel, primingReadPosition + sample));
        // The path being primed is the crossfade destination; priming is free to
        // share the observer-side warm-up scratch the comparison tests use.
        qualityPaths[static_cast<std::size_t>(transitionTo)]->process(primingScratch, qualityWarmupScratch,
                                                                     samples, primingChannels, values);
        primingReadPosition = (primingReadPosition + samples) % inputHistoryCapacity;
        primingRemaining -= samples;
    }
}

void YinYengAudioProcessor::startQualityTransition(int requestedQuality, const yinyeng::Parameters& values) {
    primeQualityPath(requestedQuality, inputScratch.getNumChannels(), values);
    transitionFrom = activeQuality;
    transitionTo = requestedQuality;
    transitionPosition = 0;
    crossfadingQuality = transitionFrom != transitionTo;
}

int YinYengAudioProcessor::getNumPrograms() {
    return static_cast<int>(yinyeng::presets::all().size());
}

const juce::String YinYengAudioProcessor::getProgramName(int index) {
    const auto presets = yinyeng::presets::all();
    return index >= 0 && index < static_cast<int>(presets.size()) ? presets[static_cast<std::size_t>(index)].name : juce::String{};
}

void YinYengAudioProcessor::setParameterValue(const juce::String& id, float value) {
    if (auto* parameter = parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void YinYengAudioProcessor::applyPreset(const yinyeng::presets::FactoryPreset& preset) {
    setParameterValue("yin", preset.yin);
    setParameterValue("yang", preset.yang);
    setParameterValue("input", preset.inputDb);
    setParameterValue("mix", preset.mix);
    setParameterValue("output", preset.outputDb);
    setParameterValue("autoGain", preset.autoGain ? 1.0f : 0.0f);
    setParameterValue("quality", static_cast<float>(preset.quality));
    setParameterValue("analogFinish", 0.0f);
    setParameterValue("bypass", 0.0f);
    // Factory presets store independent yin/yang values. An engaged link
    // reroutes yin onto the yang path and would silently replace the preset's
    // yang setting, so loading a preset releases the link.
    setParameterValue("link", 0.0f);
}

void YinYengAudioProcessor::setCurrentProgram(int index) {
    const auto presets = yinyeng::presets::all();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;
    currentProgram.store(index, std::memory_order_relaxed);
    applyPreset(presets[static_cast<std::size_t>(index)]);
}

void YinYengAudioProcessor::saveUserPreset(const juce::String& name) {
    if (name.isEmpty())
        return;
    auto presetTree = parameters.state.getChildWithName("PRESETS");
    if (!presetTree.isValid()) {
        presetTree = juce::ValueTree("PRESETS");
        parameters.state.addChild(presetTree, -1, nullptr);
    }
    for (int index = presetTree.getNumChildren(); --index >= 0;) {
        if (presetTree.getChild(index).getProperty("name").toString() == name)
            presetTree.removeChild(index, nullptr);
    }
    juce::ValueTree preset("PRESET");
    preset.setProperty("name", name, nullptr);
    for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link" })
        preset.setProperty(id, getParam(parameters, id), nullptr);
    presetTree.addChild(preset, -1, nullptr);
}

bool YinYengAudioProcessor::loadUserPreset(const juce::String& name) {
    const auto presetTree = parameters.state.getChildWithName("PRESETS");
    for (int index = 0; index < presetTree.getNumChildren(); ++index) {
        const auto preset = presetTree.getChild(index);
        if (preset.getType() != juce::Identifier("PRESET") || preset.getProperty("name").toString() != name)
            continue;
        for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link" })
            setParameterValue(id, static_cast<float>(preset.getProperty(id, getParam(parameters, id))));
        return true;
    }
    return false;
}

juce::StringArray YinYengAudioProcessor::listUserPresets() const {
    juce::StringArray names;
    const auto presetTree = parameters.state.getChildWithName("PRESETS");
    for (int index = 0; index < presetTree.getNumChildren(); ++index) {
        const auto preset = presetTree.getChild(index);
        if (preset.getType() == juce::Identifier("PRESET"))
            names.add(preset.getProperty("name").toString());
    }
    return names;
}

juce::ValueTree YinYengAudioProcessor::validatedState(const juce::ValueTree& state) const {
    auto sanitized = state.createCopy();
    if (!sanitized.getChildWithName("PRESETS").isValid())
        sanitized.addChild(juce::ValueTree("PRESETS"), -1, nullptr);

    const auto sanitize = [](const juce::RangedAudioParameter& parameter, float value) {
        const auto fallback = parameter.convertFrom0to1(parameter.getDefaultValue());
        if (!std::isfinite(value))
            return fallback;
        const auto range = parameter.getNormalisableRange();
        return juce::jlimit(range.start, range.end, value);
    };

    // APVTS stores each public parameter as a PARAM child; a corrupt or foreign
    // session can carry NaN or out-of-range values here, so validate them before
    // they reach replaceState().
    for (auto child : sanitized) {
        if (child.getType() != juce::Identifier("PARAM"))
            continue;
        const auto id = child.getProperty("id").toString();
        const auto* parameter = parameters.getParameter(id);
        if (parameter == nullptr) {
            continue;
        }
        child.setProperty("value", sanitize(*parameter, static_cast<float>(child.getProperty("value"))),
                          nullptr);
    }

    for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link" }) {
        if (sanitized.hasProperty(id)) {
            if (const auto* parameter = parameters.getParameter(id)) {
                sanitized.setProperty(id, sanitize(*parameter, static_cast<float>(sanitized.getProperty(id))),
                                      nullptr);
            }
        }
    }
    for (auto presetTree : sanitized) {
        if (presetTree.getType() != juce::Identifier("PRESETS"))
            continue;
        for (auto preset : presetTree) {
            if (preset.getType() != juce::Identifier("PRESET"))
                continue;
            for (const auto& id : { "yin", "yang", "input", "mix", "output", "autoGain", "quality", "analogFinish", "bypass", "link" }) {
                if (const auto* parameter = parameters.getParameter(id)) {
                    const auto fallback = parameter->convertFrom0to1(parameter->getDefaultValue());
                    const auto actual = static_cast<float>(preset.getProperty(id, fallback));
                    preset.setProperty(id, sanitize(*parameter, actual), nullptr);
                }
            }
        }
    }
    return sanitized;
}

void YinYengAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    if (auto state = parameters.copyState(); state.isValid()) {
        state.setProperty("selectedFactoryPreset", currentProgram.load(std::memory_order_relaxed), nullptr);
        if (!state.getChildWithName("PRESETS").isValid())
            state.addChild(juce::ValueTree("PRESETS"), -1, nullptr);
        copyXmlToBinary(*state.createXml(), destinationData);
    }
}

void YinYengAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (const auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr) {
        const auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid() && state.getType() == parameters.state.getType()) {
            const auto sanitized = validatedState(state);
            parameters.replaceState(sanitized);
            currentProgram.store(juce::jlimit(0, getNumPrograms() - 1,
                                              static_cast<int>(sanitized.getProperty("selectedFactoryPreset", 0))),
                                 std::memory_order_relaxed);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new YinYengAudioProcessor();
}
