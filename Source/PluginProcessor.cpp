#include "PluginProcessor.h"

#include <cmath>
#include <cstring>

namespace {
constexpr double kQualityTransitionSeconds = 0.015;
constexpr double kBypassRampSeconds = 0.010;
constexpr double kMeterDecaySeconds = 0.350;
constexpr float kStereoComponentTolerance = 1.045f;
// Bound internal oversampled chunks so large host buffers (2048-4096) keep scratch
// buffers inside L1/L2 cache and cut per-instance RAM by >90%.
constexpr int kMaxInternalChunkSize = 256;

inline float readParam(const juce::RangedAudioParameter* parameter) noexcept {
    return parameter != nullptr ? parameter->convertFrom0to1(parameter->getValue()) : 0.0f;
}

float getParam(const juce::AudioProcessorValueTreeState& state, const char* id) {
    return readParam(state.getParameter(id));
}
}

void YinYengAudioProcessor::IntegerDelay::prepare(int channels, int delaySamples) {
    jassert(channels <= static_cast<int>(positions.size()));
    delay = delaySamples;
    ring.setSize(channels, juce::jmax(1, delaySamples), false, false, true);
    reset();
}

void YinYengAudioProcessor::IntegerDelay::reset() noexcept {
    ring.clear();
    positions.fill(0);
}

void YinYengAudioProcessor::IntegerDelay::processBlock(int channel, const float* input,
                                                       float* output, int numSamples) noexcept {
    if (delay == 0) {
        if (output != input)
            std::memcpy(output, input, static_cast<std::size_t>(numSamples) * sizeof(float));
        return;
    }
    auto* data = ring.getWritePointer(channel);
    auto position = positions[static_cast<std::size_t>(channel)];
    int done = 0;
    while (done < numSamples) {
        const auto chunk = juce::jmin(numSamples - done, delay - position);
        if (output == input) {
            for (int i = 0; i < chunk; ++i) {
                const auto delayed = data[position + i];
                data[position + i] = input[done + i];
                output[done + i] = delayed;
            }
        } else {
            std::memcpy(output + done, data + position, static_cast<std::size_t>(chunk) * sizeof(float));
            std::memcpy(data + position, input + done, static_cast<std::size_t>(chunk) * sizeof(float));
        }
        position += chunk;
        if (position == delay)
            position = 0;
        done += chunk;
    }
    positions[static_cast<std::size_t>(channel)] = position;
}

void YinYengAudioProcessor::IntegerDelay::pushBlock(int channel, const float* input,
                                                    int numSamples) noexcept {
    if (delay == 0)
        return;
    auto* data = ring.getWritePointer(channel);
    auto position = positions[static_cast<std::size_t>(channel)];
    // Only the last min(numSamples, delay) samples survive in the ring.
    int srcOffset = 0;
    if (numSamples >= delay) {
        srcOffset = numSamples - delay;
        position = (position + srcOffset) % delay;
        numSamples = delay;
    }
    int done = 0;
    while (done < numSamples) {
        const auto chunk = juce::jmin(numSamples - done, delay - position);
        std::memcpy(data + position, input + srcOffset + done,
                    static_cast<std::size_t>(chunk) * sizeof(float));
        position += chunk;
        if (position == delay)
            position = 0;
        done += chunk;
    }
    positions[static_cast<std::size_t>(channel)] = position;
}

void YinYengAudioProcessor::SharedPathScratch::prepare(int maxChunkSize, int maxFactor, int channels) {
    const auto upBlock = maxChunkSize * maxFactor;
    upL.setSize(1, upBlock, false, false, true);
    upR.setSize(1, upBlock, false, false, true);
    tmp2x.setSize(2, maxChunkSize * 2, false, false, true);
    tmp4x.setSize(2, maxFactor >= 8 ? maxChunkSize * 4 : 1, false, false, true);
    downScratch.setSize(juce::jmax(2, channels), maxChunkSize, false, false, true);
    osScratch.tmp2xL = tmp2x.getWritePointer(0);
    osScratch.tmp2xR = tmp2x.getWritePointer(1);
    osScratch.tmp4xL = tmp4x.getWritePointer(0);
    osScratch.tmp4xR = tmp4x.getWritePointer(1);
}

YinYengAudioProcessor::QualityPath::QualityPath(std::size_t oversamplingStages,
                                                yinyeng::StereoOversamplerBase& oversamplerRef,
                                                SharedPathScratch& sharedScratch)
    : stages(oversamplingStages), oversampler(oversamplerRef), shared(sharedScratch) {}

void YinYengAudioProcessor::QualityPath::prepare(double sampleRate, int maxChunkSize, int /*channels*/) {
    // Drop one oversampling stage per doubling of the host rate above 48 kHz:
    // the internal rate stays near the tier's 48 kHz value, so the DSP sounds
    // the same at 96/192 kHz without paying for a deeper oversample.
    const int shift = juce::jmax(0, juce::roundToInt(std::log2(juce::jmax(1.0, sampleRate) / 48000.0)));
    activeStages = static_cast<std::size_t>(juce::jlimit(1, 3, static_cast<int>(stages) - shift));
    oversampler.setActiveStages(activeStages);
    const auto rawLatency = oversampler.latencySamples();
    latencySamples = static_cast<int>(std::ceil(rawLatency));
    // The oversampler round trip is fractional (e.g. 46.5 samples); delaying
    // the oversampled signal by the remainder makes it exactly latencySamples.
    fractionDelay = static_cast<int>(std::lround((latencySamples - rawLatency)
                                                 * static_cast<double>(1 << activeStages)));
    jassert(fractionDelay <= static_cast<int>(fractionHistory[0].size()));

    dsp.prepare(sampleRate * static_cast<double>(1u << activeStages),
                static_cast<std::size_t>(maxChunkSize) * (1u << activeStages));
    processCalls = 0;
    silenceTailSamples = static_cast<std::size_t>(sampleRate * 3.0);
    reset();
}

void YinYengAudioProcessor::QualityPath::reset() {
    oversampler.reset();
    compensationDelay.reset();
    dsp.reset();
    for (auto& history : fractionHistory)
        history.fill(0.0f);
    silentInputSamples = 0;
}

void YinYengAudioProcessor::QualityPath::process(const juce::AudioBuffer<float>& input,
                                                  juce::AudioBuffer<float>& output,
                                                  int numSamples, int channels,
                                                  const yinyeng::Parameters& values) {
    ++processCalls;
    auto silent = true;
    for (int channel = 0; channel < channels && silent; ++channel) {
        const auto range = juce::FloatVectorOperations::findMinAndMax(input.getReadPointer(channel), numSamples);
        silent = range.getStart() == 0.0f && range.getEnd() == 0.0f;
    }
    if (silent && silentInputSamples > silenceTailSamples) {
        dsp.setParameters(values);
        dsp.skipSilence(static_cast<std::size_t>(numSamples) << activeStages);
        for (int channel = 0; channel < channels; ++channel)
            output.clear(channel, 0, numSamples);
        return;
    }

    const auto* inL = input.getReadPointer(0);
    const auto* inR = channels > 1 ? input.getReadPointer(1) : inL;
    auto* upLB = shared.upL.getWritePointer(0);
    auto* upRB = shared.upR.getWritePointer(0);
    oversampler.up(inL, inR, numSamples, upLB, upRB, shared.osScratch);
    dsp.setParameters(values);
    dsp.processStereo(upLB, upRB, static_cast<std::size_t>(numSamples) << activeStages);
    if (fractionDelay > 0) {
        // Block shift instead of a per-sample shift register; fractionDelay <= 1 << activeStages <= upCount.
        const auto upCount = numSamples << static_cast<int>(activeStages);
        const auto last = static_cast<std::size_t>(fractionDelay - 1);
        float* buffers[] = { upLB, upRB };
        for (std::size_t channel = 0; channel < 2; ++channel) {
            auto& history = fractionHistory[channel];
            auto* buffer = buffers[channel];
            std::array<float, 8> newest {};
            std::copy(buffer + upCount - fractionDelay, buffer + upCount, newest.begin());
            std::memmove(buffer + fractionDelay, buffer, static_cast<std::size_t>(upCount - fractionDelay) * sizeof(float));
            for (std::size_t k = 0; k <= last; ++k)
                buffer[k] = history[last - k];
            for (std::size_t k = 0; k <= last; ++k)
                history[k] = newest[last - k];
        }
    }
    oversampler.down(upLB, upRB, shared.downScratch.getWritePointer(0),
                     shared.downScratch.getWritePointer(1), numSamples, shared.osScratch);

    for (int channel = 0; channel < channels; ++channel) {
        compensationDelay.processBlock(channel, shared.downScratch.getReadPointer(channel),
                                       output.getWritePointer(channel), numSamples);
    }

    // Quiet time only counts once the output tail is below -100 dBFS: the
    // YANG coupling capacitor discharges over seconds, and skipping while it
    // is still audible-adjacent would cut it as a step.
    auto quiet = silent;
    for (int channel = 0; channel < channels && quiet; ++channel)
        quiet = output.getMagnitude(channel, 0, numSamples) < 1.0e-5f;
    silentInputSamples = quiet ? silentInputSamples + static_cast<std::size_t>(numSamples) : 0;
}

YinYengAudioProcessor::YinYengAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    yinParam = parameters.getParameter(yinyeng::params::kYin);
    yangParam = parameters.getParameter(yinyeng::params::kYang);
    inputParam = parameters.getParameter(yinyeng::params::kInput);
    mixParam = parameters.getParameter(yinyeng::params::kMix);
    outputParam = parameters.getParameter(yinyeng::params::kOutput);
    autoGainParam = parameters.getParameter(yinyeng::params::kAutoGain);
    qualityParam = parameters.getParameter(yinyeng::params::kQuality);
    analogFinishParam = parameters.getParameter(yinyeng::params::kAnalogFinish);
    bypassParam = parameters.getParameter(yinyeng::params::kBypass);
    linkParam = parameters.getParameter(yinyeng::params::kLink);
    punishParam = parameters.getParameter(yinyeng::params::kPunish);
    parameters.state.addChild(juce::ValueTree("PRESETS"), -1, nullptr);
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

YinYengAudioProcessor::~YinYengAudioProcessor() {
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout YinYengAudioProcessor::createParameterLayout() {
    using Float = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> result;
    result.push_back(std::make_unique<Float>(yinyeng::params::kYin, "Yin", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>(yinyeng::params::kYang, "Yang", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    result.push_back(std::make_unique<Float>(yinyeng::params::kInput, "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<Float>(yinyeng::params::kMix, "Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f));
    result.push_back(std::make_unique<Float>(yinyeng::params::kOutput, "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, "dB"));
    result.push_back(std::make_unique<SnappedAudioParameterBool>(yinyeng::params::kAutoGain, "Auto Gain", false));
    result.push_back(std::make_unique<juce::AudioParameterChoice>(yinyeng::params::kQuality, "Quality", juce::StringArray { "Eco", "Normal", "High" }, 1));
    result.push_back(std::make_unique<SnappedAudioParameterBool>(yinyeng::params::kAnalogFinish, "Analog Finish", false));
    result.push_back(std::make_unique<SnappedAudioParameterBool>(yinyeng::params::kBypass, "Bypass", false));
    result.push_back(std::make_unique<SnappedAudioParameterBool>(yinyeng::params::kLink, "Link", false));
    // Appended last so saved sessions and host automation keep their indexes.
    result.push_back(std::make_unique<SnappedAudioParameterBool>(yinyeng::params::kPunish, "Punish", false));
    return { result.begin(), result.end() };
}

void YinYengAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const auto chunkSize = juce::jlimit(1, kMaxInternalChunkSize, juce::jmax(1, samplesPerBlock));
    const auto channels = juce::jmax(1, getTotalNumInputChannels());
    auto maximumLatency = 0;
    auto maximumFactor = 2;
    for (auto* path : qualityPaths) {
        path->prepare(sampleRate, chunkSize, channels);
        maximumLatency = juce::jmax(maximumLatency, path->latencySamples);
        maximumFactor = juce::jmax(maximumFactor, 1 << static_cast<int>(path->activeStages));
    }
    sharedPathScratch.prepare(chunkSize, maximumFactor, channels);
    for (auto* path : qualityPaths) {
        path->compensationSamples = maximumLatency - path->latencySamples;
        path->compensationDelay.prepare(channels, path->compensationSamples);
    }

    // Stereo component-tolerance detune: emulate the L/R part spread of a
    // real analogue unit (about 4.5% on the right channel's YANG circuit).
    // The left channel keeps the reference values, so mono renders and the
    // mono bit-identity contract stay untouched.
    for (auto* path : qualityPaths)
        path->dsp.setStereoComponentTolerance(channels > 1 ? kStereoComponentTolerance : 1.0f);

    inputScratch.setSize(channels, chunkSize, false, false, true);
    outputScratch.setSize(channels, chunkSize, false, false, true);
    transitionScratch.setSize(channels, chunkSize, false, false, true);
    primingScratch.setSize(channels, chunkSize, false, false, true);
    bypassDelay.prepare(channels, maximumLatency);
    inputHistoryCapacity = chunkSize; // primeQualityPath reads only the newest chunk
    inputHistory.setSize(channels, inputHistoryCapacity, false, false, true);
    inputHistoryWritePosition = 0;
    inputHistorySize = 0;
    activeQuality = qualityIndex(readParam(qualityParam));
    transitionFrom = activeQuality;
    transitionTo = activeQuality;
    transitionSamples = juce::jmax(1, juce::roundToInt(sampleRate * kQualityTransitionSeconds));
    transitionPosition = 0;
    pendingQuality = -1;
    crossfadingQuality = false;
    wetSuspendedByBypass = false;
    bypassDryMix = readParam(bypassParam) >= 0.5f ? 1.0f : 0.0f;
    bypassMixStep = 1.0f / static_cast<float>(juce::jmax(1, juce::roundToInt(sampleRate * kBypassRampSeconds)));
    meterDecay = std::exp(-1.0f / static_cast<float>(sampleRate * kMeterDecaySeconds));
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
    activeQuality = qualityIndex(getParam(parameters, yinyeng::params::kQuality));
    transitionFrom = activeQuality;
    transitionTo = activeQuality;
    transitionPosition = 0;
    pendingQuality = -1;
    crossfadingQuality = false;
    wetSuspendedByBypass = false;
    bypassDryMix = getParam(parameters, yinyeng::params::kBypass) >= 0.5f ? 1.0f : 0.0f;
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
    return parameters.getParameter(yinyeng::params::kBypass);
}

void YinYengAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const auto values = currentParameters();
    const auto channels = juce::jmin(buffer.getNumChannels(), inputScratch.getNumChannels());
    const auto totalSamples = buffer.getNumSamples();
    if (channels == 0 || totalSamples == 0)
        return;

    const auto preparedBlockSize = inputScratch.getNumSamples();
    if (preparedBlockSize <= 0)
        return;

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
    const auto requestedQuality = qualityIndex(readParam(qualityParam));
    const auto targetBypassMix = values.bypass ? 1.0f : 0.0f;
    const auto isSettledBypass = [&]() noexcept {
        return targetBypassMix == 1.0f && bypassDryMix == 1.0f
            && !crossfadingQuality && pendingQuality < 0;
    };
    if (wetSuspendedByBypass && !(isSettledBypass() && requestedQuality == activeQuality)) {
        // The wet chain stopped while bypassed; refill it from the newest
        // input block before it becomes audible again.
        primeQualityPath(activeQuality, channels, processedValues);
        wetSuspendedByBypass = false;
    }
    if (!crossfadingQuality && requestedQuality != activeQuality)
        startQualityTransition(requestedQuality, channels, processedValues);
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

    // Settled full bypass: only the latency-aligned dry path is audible, so
    // skip the oversampled wet chain entirely (like a host-level bypass).
    if (isSettledBypass()) {
        wetSuspendedByBypass = true;
        for (int channel = 0; channel < channels; ++channel)
            bypassDelay.processBlock(channel, inputScratch.getReadPointer(channel),
                                     outputScratch.getWritePointer(channel), samples);
    } else {
        const auto fromQuality = crossfadingQuality ? transitionFrom : activeQuality;
        const auto toQuality = crossfadingQuality ? transitionTo : activeQuality;

        qualityPaths[static_cast<std::size_t>(fromQuality)]->process(inputScratch, outputScratch, samples, channels, processedValues);
        if (crossfadingQuality) {
            qualityPaths[static_cast<std::size_t>(toQuality)]->process(inputScratch, transitionScratch, samples, channels, processedValues);
            auto transitionEndedAt = samples;
            for (int sample = 0; sample < samples; ++sample) {
                const auto fraction = static_cast<float>(transitionPosition) / static_cast<float>(transitionSamples);
                const auto [fromGain, toGain] = crossfadeGains(fraction);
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

        // Catch downsampler reconstruction overshoot above the 0.961 knee; skip the
        // per-sample ceiling loop entirely when the block is already below the knee.
        for (int channel = 0; channel < channels; ++channel) {
            auto* data = outputScratch.getWritePointer(channel);
            const auto range = juce::FloatVectorOperations::findMinAndMax(data, samples);
            if (range.getStart() < -0.961f || range.getEnd() > 0.961f) {
                for (int sample = 0; sample < samples; ++sample)
                    data[sample] = yinyeng::applyOutputCeiling(data[sample]);
            }
        }

        if (std::abs(bypassDryMix - targetBypassMix) < 1.0e-6f) {
            bypassDryMix = targetBypassMix;
            // Settled ramp: the per-sample step is exactly zero, so the gains are constant for the block.
            if (bypassDryMix <= 0.0f) {
                // Keep bypassDelay aligned in case bypass engages later, without mixing dry into wet.
                for (int channel = 0; channel < channels; ++channel)
                    bypassDelay.pushBlock(channel, inputScratch.getReadPointer(channel), samples);
            } else {
                const auto processedGain = 1.0f - bypassDryMix;
                const auto bypassGain = bypassDryMix;
                for (int channel = 0; channel < channels; ++channel) {
                    const auto* input = inputScratch.getReadPointer(channel);
                    auto* output = outputScratch.getWritePointer(channel);
                    for (int sample = 0; sample < samples; ++sample) {
                        const auto dry = bypassDelay.process(channel, input[sample]);
                        output[sample] = output[sample] * processedGain + dry * bypassGain;
                    }
                }
            }
        } else {
            for (int sample = 0; sample < samples; ++sample) {
                bypassDryMix += std::copysign(juce::jmin(bypassMixStep, std::abs(targetBypassMix - bypassDryMix)),
                                              targetBypassMix - bypassDryMix);
                if (std::abs(targetBypassMix - bypassDryMix) < 1.0e-5f)
                    bypassDryMix = targetBypassMix;
                const auto processedGain = 1.0f - bypassDryMix;
                const auto bypassGain = bypassDryMix;
                for (int channel = 0; channel < channels; ++channel) {
                    const auto dry = bypassDelay.process(channel, inputScratch.getSample(channel, sample));
                    outputScratch.setSample(channel, sample, outputScratch.getSample(channel, sample) * processedGain
                                                        + dry * bypassGain);
                }
            }
        }
    }

    for (int channel = 0; channel < channels; ++channel)
        buffer.copyFrom(channel, bufferOffset, outputScratch, channel, 0, samples);
    updateMeters(inputScratch, outputScratch, samples, channels);
    appendInputHistory(samples, channels);

    if (!crossfadingQuality && pendingQuality >= 0) {
        const auto nextQuality = pendingQuality;
        pendingQuality = -1;
        startQualityTransition(nextQuality, channels, processedValues);
    }
}

int YinYengAudioProcessor::qualityIndex(float value) noexcept {
    return juce::jlimit(0, 2, juce::roundToInt(value));
}

yinyeng::Parameters YinYengAudioProcessor::currentParameters() const {
    yinyeng::Parameters values;
    values.yin = readParam(yinParam);
    values.yang = readParam(yangParam);
    // Linked mode: yin drives both macros; yang's stored value is untouched
    // so unlinking restores the independent setting.
    if (readParam(linkParam) >= 0.5f)
        values.yang = values.yin;
    values.inputDb = readParam(inputParam);
    values.mix = readParam(mixParam);
    values.outputDb = readParam(outputParam);
    values.autoGain = readParam(autoGainParam) >= 0.5f;
    values.analogFinish = readParam(analogFinishParam) >= 0.5f;
    values.punish = readParam(punishParam) >= 0.5f;
    values.bypass = readParam(bypassParam) >= 0.5f;
    return values;
}

std::pair<float, float> YinYengAudioProcessor::crossfadeGains(float fraction) noexcept {
    // Both quality paths carry the same program, so their outputs add like
    // one signal: linear gains keep the level, equal-power ones bulged +3 dB.
    const auto f = juce::jlimit(0.0f, 1.0f, fraction);
    return { 1.0f - f, f };
}

void YinYengAudioProcessor::updateMeters(const juce::AudioBuffer<float>& input,
                                         const juce::AudioBuffer<float>& output,
                                         int numSamples, int channels) noexcept {
    float inputBlockPeak = 0.0f;
    float outputBlockPeak = 0.0f;
    for (int channel = 0; channel < channels; ++channel) {
        inputBlockPeak = juce::jmax(inputBlockPeak, input.getMagnitude(channel, 0, numSamples));
        outputBlockPeak = juce::jmax(outputBlockPeak, output.getMagnitude(channel, 0, numSamples));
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
    if (inputHistoryCapacity <= 0)
        return;

    auto position = inputHistoryWritePosition;
    for (int copied = 0; copied < numSamples;) {
        const auto count = juce::jmin(numSamples - copied, inputHistoryCapacity - position);
        for (int channel = 0; channel < channels; ++channel)
            inputHistory.copyFrom(channel, position, inputScratch, channel, copied, count);
        position = position + count == inputHistoryCapacity ? 0 : position + count;
        copied += count;
    }
    inputHistoryWritePosition = position;
    inputHistorySize = juce::jmin(inputHistorySize + numSamples, inputHistoryCapacity);
}

void YinYengAudioProcessor::primeQualityPath(int quality, int channels, const yinyeng::Parameters& values) {
    auto& path = *qualityPaths[static_cast<std::size_t>(quality)];
    path.reset();
    // A quality request is handled on the real-time thread.  Replaying the
    // entire history here scales with sample rate and can turn one callback
    // into dozens of oversampled process calls.  Prime with only the newest
    // prepared block; the 15 ms output crossfade masks the bounded cold start.
    const auto samples = juce::jmin(inputHistorySize, primingScratch.getNumSamples());
    if (samples <= 0 || inputHistoryCapacity <= 0)
        return;

    const auto readPosition = (inputHistoryWritePosition - samples + inputHistoryCapacity)
        % inputHistoryCapacity;
    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < samples; ++sample)
            primingScratch.setSample(channel, sample,
                                    inputHistory.getSample(channel, (readPosition + sample) % inputHistoryCapacity));
    // transitionScratch is idle here because priming runs before any crossfade render.
    path.process(primingScratch, transitionScratch, samples, channels, values);
}

void YinYengAudioProcessor::startQualityTransition(int requestedQuality, int channels, const yinyeng::Parameters& values) {
    primeQualityPath(requestedQuality, channels, values);
    // One primed block fills the filters, but the envelopes and auto gain need
    // seconds; without this the new path entered up to +7.8 dB hot.
    qualityPaths[static_cast<std::size_t>(requestedQuality)]->dsp.copyProgramStateFrom(
        qualityPaths[static_cast<std::size_t>(activeQuality)]->dsp);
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

void YinYengAudioProcessor::setParameterValue(juce::StringRef id, float value) {
    if (auto* parameter = parameters.getParameter(id)) {
        const auto normalised = parameter->convertTo0to1(value);
        const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
        if (messageManager == nullptr || messageManager->isThisTheMessageThread()) {
            parameter->setValueNotifyingHost(normalised);
        } else {
            // Audio-thread callers such as VST3 program changes cannot notify host or UI inline.
            parameter->setValue(normalised);
            pendingPresetGeneration.fetch_add(1, std::memory_order_acq_rel);
        }
    }
}

void YinYengAudioProcessor::flushPendingPresetNotifications() {
    const auto generation = pendingPresetGeneration.load(std::memory_order_acquire);
    if (generation == syncedPresetGeneration)
        return;
    for (const auto* id : yinyeng::params::kAll) {
        if (auto* parameter = parameters.getParameter(id))
            parameter->sendValueChangedMessageToListeners(parameter->getValue());
    }
    syncedPresetGeneration = generation;
}

void YinYengAudioProcessor::timerCallback() {
    flushPendingPresetNotifications();
}

void YinYengAudioProcessor::applyPreset(const yinyeng::presets::FactoryPreset& preset) {
    setParameterValue(yinyeng::params::kYin, preset.yin);
    setParameterValue(yinyeng::params::kYang, preset.yang);
    setParameterValue(yinyeng::params::kInput, preset.inputDb);
    setParameterValue(yinyeng::params::kMix, preset.mix);
    setParameterValue(yinyeng::params::kOutput, preset.outputDb);
    setParameterValue(yinyeng::params::kAutoGain, preset.autoGain ? 1.0f : 0.0f);
    setParameterValue(yinyeng::params::kQuality, static_cast<float>(preset.quality));
    setParameterValue(yinyeng::params::kAnalogFinish, 0.0f);
    setParameterValue(yinyeng::params::kPunish, 0.0f);
    // Factory presets store independent yin/yang values. An engaged link
    // reroutes yin onto the yang path and would silently replace the preset's
    // yang setting, so loading a preset releases the link.
    setParameterValue(yinyeng::params::kLink, 0.0f);
}

void YinYengAudioProcessor::setCurrentProgram(int index) {
    const auto presets = yinyeng::presets::all();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;
    currentProgram.store(index, std::memory_order_relaxed);
    factoryPresetApplied.store(true, std::memory_order_relaxed);
    applyPreset(presets[static_cast<std::size_t>(index)]);
    factoryPresetGeneration.fetch_add(1, std::memory_order_release);
}

void YinYengAudioProcessor::saveUserPreset(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return;
    const juce::ScopedLock lock(presetStateLock);
    auto presetTree = parameters.state.getChildWithName("PRESETS");
    if (!presetTree.isValid()) {
        presetTree = juce::ValueTree("PRESETS");
        parameters.state.addChild(presetTree, -1, nullptr);
    }
    for (int index = presetTree.getNumChildren(); --index >= 0;) {
        if (presetTree.getChild(index).getProperty("name").toString() == trimmed)
            presetTree.removeChild(index, nullptr);
    }
    juce::ValueTree preset("PRESET");
    preset.setProperty("name", trimmed, nullptr);
    for (const auto* id : yinyeng::params::kAll)
        preset.setProperty(id, getParam(parameters, id), nullptr);
    presetTree.addChild(preset, -1, nullptr);
    factoryPresetApplied.store(false, std::memory_order_relaxed);
    userPresetListGeneration.fetch_add(1, std::memory_order_relaxed);
}

bool YinYengAudioProcessor::loadUserPreset(const juce::String& name) {
    juce::ValueTree preset;
    {
        const juce::ScopedLock lock(presetStateLock);
        const auto presetTree = parameters.state.getChildWithName("PRESETS");
        for (int index = 0; index < presetTree.getNumChildren() && !preset.isValid(); ++index) {
            const auto child = presetTree.getChild(index);
            if (child.getType() == juce::Identifier("PRESET") && child.getProperty("name").toString() == name)
                preset = child.createCopy();
        }
    }
    if (!preset.isValid())
        return false;
    for (const auto* id : yinyeng::params::kAll) {
        // Bypass is a host-level switch; recalling a preset must not silence or un-silence the plugin.
        if (std::strcmp(id, yinyeng::params::kBypass) == 0)
            continue;
        setParameterValue(id, static_cast<float>(preset.getProperty(id, getParam(parameters, id))));
    }
    factoryPresetApplied.store(false, std::memory_order_relaxed);
    return true;
}

juce::StringArray YinYengAudioProcessor::listUserPresets() const {
    juce::StringArray names;
    const juce::ScopedLock lock(presetStateLock);
    const auto presetTree = parameters.state.getChildWithName("PRESETS");
    for (int index = 0; index < presetTree.getNumChildren(); ++index) {
        const auto preset = presetTree.getChild(index);
        if (preset.getType() == juce::Identifier("PRESET")) {
            const auto name = preset.getProperty("name").toString().trim();
            if (name.isNotEmpty())
                names.add(name);
        }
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
        // Clamping alone can leave a fractional AudioParameterChoice value
        // (e.g. 1.5). The ComboBox truncates it to "Normal" while qualityIndex()
        // rounds to "High", so snap to a legal value before the state is used.
        return range.snapToLegalValue(juce::jlimit(range.start, range.end, value));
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
        const auto fallback = parameter->convertFrom0to1(parameter->getDefaultValue());
        child.setProperty("value",
                          sanitize(*parameter, static_cast<float>(child.getProperty("value", fallback))), nullptr);
    }

    for (const auto* id : yinyeng::params::kAll) {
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
        juce::StringArray seenNames;
        for (int index = presetTree.getNumChildren(); --index >= 0;) {
            auto preset = presetTree.getChild(index);
            if (preset.getType() != juce::Identifier("PRESET"))
                continue;
            const auto name = preset.getProperty("name").toString().trim();
            if (name.isEmpty() || seenNames.contains(name)) {
                presetTree.removeChild(index, nullptr);
                continue;
            }
            seenNames.add(name);
            preset.setProperty("name", name, nullptr);
            for (const auto* id : yinyeng::params::kAll) {
                if (const auto* parameter = parameters.getParameter(id)) {
                    const auto fallback = parameter->convertFrom0to1(parameter->getDefaultValue());
                    const auto actual = static_cast<float>(preset.getProperty(id, fallback));
                    preset.setProperty(id, sanitize(*parameter, actual), nullptr);
                }
            }
        }
    }
    const auto sanitizedInt = [](const juce::var& value, int fallback) {
        double number = 0.0;
        if (value.isInt() || value.isInt64() || value.isDouble())
            number = static_cast<double>(value);
        else if (value.isString())
            number = value.toString().getDoubleValue();
        else
            return fallback;
        return std::isfinite(number)
            ? static_cast<int>(juce::jlimit(-1.0e6, 1.0e6, number))
            : fallback;
    };
    const auto sanitizedBool = [](const juce::var& value) {
        if (value.isBool())
            return static_cast<bool>(value);
        if (value.isInt() || value.isInt64())
            return static_cast<juce::int64>(value) != 0;
        if (value.isDouble()) {
            const auto number = static_cast<double>(value);
            return std::isfinite(number) && number != 0.0;
        }
        if (value.isString()) {
            const auto text = value.toString();
            return text == "1" || text.equalsIgnoreCase("true");
        }
        return false;
    };
    const auto programCount = static_cast<int>(yinyeng::presets::all().size());
    sanitized.setProperty("selectedFactoryPreset",
                          juce::jlimit(0, juce::jmax(0, programCount - 1),
                                       sanitizedInt(sanitized.getProperty("selectedFactoryPreset", 0), 0)),
                          nullptr);
    sanitized.setProperty("factoryPresetApplied",
                          sanitizedBool(sanitized.getProperty("factoryPresetApplied", false)), nullptr);
    return sanitized;
}

void YinYengAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    if (const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating()) {
        if (messageManager->isThisTheMessageThread())
            // copyState() reads the APVTS cache, so replay deferred program-change notifications first.
            flushPendingPresetNotifications();
    }
    const juce::ScopedLock lock(presetStateLock);
    if (auto state = parameters.copyState(); state.isValid()) {
        // An off-message-thread program change updates the parameter's atomic
        // value with setValue() but skips the listener callback, so the APVTS
        // tree cache can still hold the previous value. copyState() flushes
        // that cache, so overwrite each PARAM on the returned copy with the
        // authoritative parameter value. Editing the copy (not the live tree)
        // avoids ValueTree callbacks and is safe from any host thread. JUCE's
        // copyState()/flushParameterValuesToValueTree() both hold the APVTS
        // valueTreeChanging lock while touching the live tree, so the two
        // paths are already serialised.
        for (auto child : state) {
            if (child.getType() != juce::Identifier("PARAM"))
                continue;
            const auto id = child.getProperty("id").toString();
            if (const auto* parameter = parameters.getParameter(id))
                child.setProperty("value", parameter->convertFrom0to1(parameter->getValue()), nullptr);
        }
        state.setProperty("selectedFactoryPreset", currentProgram.load(std::memory_order_relaxed), nullptr);
        state.setProperty("factoryPresetApplied", factoryPresetApplied.load(std::memory_order_relaxed), nullptr);
        if (!state.getChildWithName("PRESETS").isValid())
            state.addChild(juce::ValueTree("PRESETS"), -1, nullptr);
        if (const auto xml = state.createXml())
            copyXmlToBinary(*xml, destinationData);
    }
}

void YinYengAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (const auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr) {
        const auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid() && state.getType() == parameters.state.getType()) {
            const auto sanitized = validatedState(state);
            {
                const juce::ScopedLock lock(presetStateLock);
                parameters.replaceState(sanitized);
            }
            const auto program = juce::jlimit(0, getNumPrograms() - 1,
                                              static_cast<int>(sanitized.getProperty("selectedFactoryPreset", 0)));
            const auto previousProgram = currentProgram.exchange(program, std::memory_order_relaxed);
            const auto applied = static_cast<bool>(sanitized.getProperty("factoryPresetApplied", false));
            const auto previousApplied = factoryPresetApplied.exchange(applied, std::memory_order_relaxed);
            if (program != previousProgram || (applied && !previousApplied))
                factoryPresetGeneration.fetch_add(1, std::memory_order_release);
            userPresetListGeneration.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new YinYengAudioProcessor();
}
