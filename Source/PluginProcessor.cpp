#include "PluginProcessor.h"

#include <cmath>
#include <cstring>
#include <functional>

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

float sanitizeParameterValue(const juce::RangedAudioParameter& parameter, float value) {
    const auto fallback = parameter.convertFrom0to1(parameter.getDefaultValue());
    if (!std::isfinite(value))
        return fallback;
    const auto range = parameter.getNormalisableRange();
    // Clamping alone can leave a fractional AudioParameterChoice value
    // (e.g. 1.5). The ComboBox truncates it to "Normal" while qualityIndex()
    // rounds to "High", so snap to a legal value before the state is used.
    return range.snapToLegalValue(juce::jlimit(range.start, range.end, value));
}

int sanitizeIntVar(const juce::var& value, int fallback) {
    double number = 0.0;
    if (value.isInt() || value.isInt64() || value.isDouble()) {
        number = static_cast<double>(value);
    } else if (value.isString()) {
        const auto text = value.toString().trim();
        if (text.isEmpty())
            return fallback;
        int start = (text[0] == '+' || text[0] == '-') ? 1 : 0;
        if (start >= text.length())
            return fallback;
        bool sawDigit = false;
        bool sawDot = false;
        for (int i = start; i < text.length(); ++i) {
            const auto ch = text[i];
            if (ch >= '0' && ch <= '9') {
                sawDigit = true;
            } else if (ch == '.' && !sawDot) {
                sawDot = true;
            } else {
                return fallback;
            }
        }
        if (!sawDigit)
            return fallback;
        number = text.getDoubleValue();
    } else {
        return fallback;
    }
    return std::isfinite(number)
        ? static_cast<int>(juce::jlimit(-1.0e6, 1.0e6, number))
        : fallback;
}

bool sanitizeBoolVar(const juce::var& value) {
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
}

std::uint32_t fnv1aHash(const juce::String& text) noexcept {
    std::uint32_t hash = 2166136261u;
    const auto utf8 = text.toRawUTF8();
    for (const auto* ptr = reinterpret_cast<const unsigned char*>(utf8); *ptr != 0; ++ptr) {
        hash ^= *ptr;
        hash *= 16777619u;
    }
    return hash;
}

juce::String presetFileNameFor(const juce::String& trimmedName) {
    juce::String stem;
    for (int i = 0; i < trimmedName.length(); ++i) {
        const auto ch = trimmedName[i];
        const auto safe = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == ' ';
        stem << (safe ? juce::String::charToString(ch) : "_");
    }
    stem = stem.trimCharactersAtStart(". ").trimCharactersAtEnd(". ").substring(0, 48);
    if (stem.isEmpty())
        stem = "preset";
    const auto hashHex = juce::String::toHexString(static_cast<int>(fnv1aHash(trimmedName))).paddedLeft('0', 8);
    return stem + "_" + hashHex + ".yypreset";
}

juce::ValueTree loadPresetXmlFromFile(const juce::File& file) {
    if (!file.existsAsFile())
        return {};
    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("PRESET"))
        return {};
    return juce::ValueTree::fromXml(*xml);
}

bool isNamedPreset(const juce::ValueTree& preset, const juce::String& trimmedName) {
    return preset.isValid() && preset.getType() == juce::Identifier("PRESET")
        && preset.getProperty("name").toString().trim() == trimmedName;
}

void loadPresetSnapshot(const juce::AudioProcessorValueTreeState& parameters, const juce::ValueTree& preset,
                        YinYengAudioProcessor::ParameterSnapshot& snapshot) {
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        const auto* id = yinyeng::params::kAll[i];
        if (std::strcmp(id, yinyeng::params::kBypass) == 0)
            continue;
        if (const auto* parameter = parameters.getParameter(id))
            snapshot.values[i] = sanitizeParameterValue(*parameter, static_cast<float>(
                preset.getProperty(id, parameter->convertFrom0to1(parameter->getDefaultValue()))));
    }
    snapshot.valid = true;
}

bool findUserPresetOnDisk(const juce::File& diskDir, const juce::String& trimmedName, juce::ValueTree& out) {
    if (diskDir == juce::File{} || !diskDir.isDirectory())
        return false;
    const auto preferredFile = diskDir.getChildFile(presetFileNameFor(trimmedName));
    if (const auto candidate = loadPresetXmlFromFile(preferredFile); isNamedPreset(candidate, trimmedName)) {
        out = candidate;
        return true;
    }
    for (const auto& file : diskDir.findChildFiles(juce::File::findFiles, false, "*.yypreset")) {
        if (file == preferredFile)
            continue;
        if (const auto candidate = loadPresetXmlFromFile(file); isNamedPreset(candidate, trimmedName)) {
            out = candidate;
            return true;
        }
    }
    return false;
}

bool writePresetAtomically(const juce::File& target, const juce::ValueTree& preset) {
    const auto xml = preset.createXml();
    if (xml == nullptr)
        return false;
    const auto text = xml->toString();
    const auto tempFile = target.getParentDirectory().getNonexistentChildFile(
        "." + target.getFileNameWithoutExtension() + "_temp"
            + juce::String::toHexString(juce::Random::getSystemRandom().nextInt()),
        ".tmp", false);
    juce::TemporaryFile temporary(target, tempFile);
    {
        // An unbuffered stream reports short writes before the target is touched.
        juce::FileOutputStream stream(temporary.getFile(), 0);
        if (!stream.openedOk() || !stream.writeText(text, false, false, nullptr))
            return false;
    }
    if (temporary.getFile().loadFileAsString() != text)
        return false;
    return temporary.overwriteTargetFileWithTemporary();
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
      // Keep UndoManager detached from APVTS so background state save/load and audio-thread
      // program changes never race with or pollute the UI undo history.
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
    const auto percentAttributes = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float value, int maxLen) {
            const auto pct = value * 100.0f;
            const auto rounded = std::round(pct * 10.0f) * 0.1f;
            auto text = std::abs(rounded - std::round(rounded)) < 0.05f
                ? juce::String(juce::roundToInt(rounded)) + " %"
                : juce::String(rounded, 1) + " %";
            return maxLen > 0 ? text.substring(0, maxLen) : text;
        })
        .withValueFromStringFunction([](const juce::String& text) {
            return juce::jlimit(0.0f, 1.0f,
                                static_cast<float>(text.retainCharacters("0123456789.-+").getDoubleValue() / 100.0));
        });
    const auto dbAttributes = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float value, int maxLen) {
            const auto rounded = std::abs(value) < 0.05f ? 0.0f : value;
            auto text = (rounded > 0.0f ? "+" : "") + juce::String(rounded, 1) + " dB";
            return maxLen > 0 ? text.substring(0, maxLen) : text;
        })
        .withValueFromStringFunction([](const juce::String& text) {
            return juce::jlimit(-24.0f, 24.0f,
                                static_cast<float>(text.retainCharacters("0123456789.-+").getDoubleValue()));
        });
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> result;
    result.push_back(std::make_unique<Float>(yinyeng::params::kYin, "Yin", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f, percentAttributes));
    result.push_back(std::make_unique<Float>(yinyeng::params::kYang, "Yang", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f, percentAttributes));
    result.push_back(std::make_unique<Float>(yinyeng::params::kInput, "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, dbAttributes));
    result.push_back(std::make_unique<Float>(yinyeng::params::kMix, "Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f, percentAttributes));
    result.push_back(std::make_unique<Float>(yinyeng::params::kOutput, "Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, dbAttributes));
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
    flushPendingUndoClear();
    flushPendingPresetNotifications();
}

void YinYengAudioProcessor::flushPendingUndoClear() const {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr || !messageManager->isThisTheMessageThread())
        return;
    const auto generation = pendingUndoClearGeneration.load(std::memory_order_acquire);
    if (generation != syncedUndoClearGeneration) {
        undoManager.clearUndoHistory();
        undoGestureActive = false;
        pendingUndoParameterId.clear();
        syncedUndoClearGeneration = generation;
    }
}

bool YinYengAudioProcessor::canUndo() const noexcept {
    flushPendingUndoClear();
    return undoManager.canUndo();
}

bool YinYengAudioProcessor::canRedo() const noexcept {
    flushPendingUndoClear();
    return undoManager.canRedo();
}

void YinYengAudioProcessor::performUndo() {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager != nullptr && messageManager->isThisTheMessageThread()) {
        flushPendingUndoClear();
        undoGestureActive = false;
        pendingUndoParameterId.clear();
        undoManager.undo();
    }
}

void YinYengAudioProcessor::performRedo() {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager != nullptr && messageManager->isThisTheMessageThread()) {
        flushPendingUndoClear();
        undoGestureActive = false;
        pendingUndoParameterId.clear();
        undoManager.redo();
    }
}

void YinYengAudioProcessor::applySnapshot(const ParameterSnapshot& snapshot, int slot) {
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        const auto* id = yinyeng::params::kAll[i];
        if (std::strcmp(id, yinyeng::params::kBypass) == 0)
            continue;
        setParameterValue(id, snapshot.values[i]);
    }
    activeABSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

YinYengAudioProcessor::PresetSelection YinYengAudioProcessor::capturePresetSelection() const {
    const juce::ScopedLock lock(presetStateLock);
    PresetSelection selection;
    selection.factoryApplied = factoryPresetApplied.load(std::memory_order_relaxed);
    selection.factoryProgram = currentProgram.load(std::memory_order_relaxed);
    if (!selection.factoryApplied)
        selection.userPresetName = selectedUserPresetName;
    return selection;
}

void YinYengAudioProcessor::applyPresetSelection(const PresetSelection& selection) {
    {
        const juce::ScopedLock lock(presetStateLock);
        selectedUserPresetName = selection.userPresetName;
    }
    currentProgram.store(selection.factoryProgram, std::memory_order_relaxed);
    factoryPresetApplied.store(selection.factoryApplied, std::memory_order_relaxed);
}

void YinYengAudioProcessor::applyOrRecordSnapshot(const ParameterSnapshot& after, int afterSlot,
                                                  const PresetSelection& afterSelection) {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr || !messageManager->isThisTheMessageThread()) {
        applySnapshot(after, afterSlot);
        applyPresetSelection(afterSelection);
        return;
    }
    flushPendingUndoClear();
    undoGestureActive = false;
    pendingUndoParameterId.clear();
    const auto before = captureParameterSnapshot();
    const auto beforeSlot = activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0;
    const auto beforeSelection = capturePresetSelection();
    const bool selectionChanged = beforeSelection.factoryApplied != afterSelection.factoryApplied
        || beforeSelection.factoryProgram != afterSelection.factoryProgram
        || beforeSelection.userPresetName != afterSelection.userPresetName;
    bool changed = (beforeSlot != afterSlot) || selectionChanged;
    for (std::size_t i = 0; i < yinyeng::params::kAll.size() && !changed; ++i) {
        if (std::strcmp(yinyeng::params::kAll[i], yinyeng::params::kBypass) == 0)
            continue;
        if (std::abs(before.values[i] - after.values[i]) > 1.0e-6f)
            changed = true;
    }
    if (!changed) {
        applySnapshot(after, afterSlot);
        applyPresetSelection(afterSelection);
        return;
    }
    struct SnapshotUndoAction final : juce::UndoableAction {
        SnapshotUndoAction(std::function<void(const ParameterSnapshot&, int,
                                              const PresetSelection&)> applyFn,
                           ParameterSnapshot beforeSnap, int beforeSlotIn, PresetSelection beforeSelectionIn,
                           ParameterSnapshot afterSnap, int afterSlotIn, PresetSelection afterSelectionIn)
            : apply(std::move(applyFn)), before(beforeSnap), beforeSlot(beforeSlotIn),
              beforeSelection(std::move(beforeSelectionIn)),
              after(afterSnap), afterSlot(afterSlotIn), afterSelection(std::move(afterSelectionIn)) {}
        bool perform() override { apply(after, afterSlot, afterSelection); return true; }
        bool undo() override { apply(before, beforeSlot, beforeSelection); return true; }
        std::function<void(const ParameterSnapshot&, int, const PresetSelection&)> apply;
        ParameterSnapshot before;
        int beforeSlot = 0;
        PresetSelection beforeSelection;
        ParameterSnapshot after;
        int afterSlot = 0;
        PresetSelection afterSelection;
    };
    undoManager.beginNewTransaction();
    undoManager.perform(new SnapshotUndoAction(
        [this](const ParameterSnapshot& snap, int slot, const PresetSelection& selection) {
            applySnapshot(snap, slot);
            applyPresetSelection(selection);
        },
        before, beforeSlot, beforeSelection, after, afterSlot, afterSelection));
}

void YinYengAudioProcessor::beginUndoGesture(juce::StringRef parameterId) {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr || !messageManager->isThisTheMessageThread())
        return;
    flushPendingUndoClear();
    pendingUndoParameterId = juce::String(parameterId);
    if (const auto* parameter = parameters.getParameter(parameterId))
        pendingUndoValue = readParam(parameter);
    undoGestureActive = true;
}

void YinYengAudioProcessor::endUndoGesture() {
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr || !messageManager->isThisTheMessageThread() || !undoGestureActive)
        return;
    flushPendingUndoClear();
    undoGestureActive = false;
    const auto parameterId = std::move(pendingUndoParameterId);
    pendingUndoParameterId.clear();
    if (parameterId.isEmpty() || parameterId == yinyeng::params::kBypass)
        return;
    const auto* parameter = parameters.getParameter(parameterId);
    if (parameter == nullptr)
        return;
    const auto after = readParam(parameter);
    if (std::abs(pendingUndoValue - after) <= 1.0e-6f)
        return;
    struct ParameterUndoAction final : juce::UndoableAction {
        ParameterUndoAction(std::function<void(const juce::String&, float)> applyFn,
                            juce::String idIn, float beforeIn, float afterIn)
            : apply(std::move(applyFn)), id(std::move(idIn)), before(beforeIn), after(afterIn) {}
        bool perform() override {
            if (!firstRun)
                apply(id, after);
            firstRun = false;
            return true;
        }
        bool undo() override { apply(id, before); return true; }
        std::function<void(const juce::String&, float)> apply;
        juce::String id;
        float before = 0.0f;
        float after = 0.0f;
        bool firstRun = true;
    };
    undoManager.beginNewTransaction();
    undoManager.perform(new ParameterUndoAction(
        [this](const juce::String& id, float value) { setParameterValue(id, value); },
        parameterId, pendingUndoValue, after));
}

YinYengAudioProcessor::ParameterSnapshot YinYengAudioProcessor::captureParameterSnapshot() const {
    ParameterSnapshot snapshot;
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i)
        snapshot.values[i] = getParam(parameters, yinyeng::params::kAll[i]);
    snapshot.valid = true;
    return snapshot;
}

void YinYengAudioProcessor::toggleABSlot() {
    ParameterSnapshot next;
    int nextSlot = 0;
    {
        const juce::ScopedLock lock(presetStateLock);
        const auto currentSlot = activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0;
        abSnapshots[static_cast<std::size_t>(currentSlot)] = captureParameterSnapshot();
        nextSlot = 1 - currentSlot;
        auto& target = abSnapshots[static_cast<std::size_t>(nextSlot)];
        if (!target.valid)
            target = abSnapshots[static_cast<std::size_t>(currentSlot)];
        next = target;
    }
    auto afterSelection = capturePresetSelection();
    afterSelection.factoryApplied = false;
    afterSelection.userPresetName.clear();
    applyOrRecordSnapshot(next, nextSlot, afterSelection);
}

void YinYengAudioProcessor::copyActiveSlotToOther() {
    const juce::ScopedLock lock(presetStateLock);
    const auto currentSlot = activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0;
    abSnapshots[static_cast<std::size_t>(1 - currentSlot)] = captureParameterSnapshot();
}

juce::Point<int> YinYengAudioProcessor::getSavedEditorSize() const noexcept {
    return { savedEditorWidth.load(std::memory_order_relaxed),
             savedEditorHeight.load(std::memory_order_relaxed) };
}

void YinYengAudioProcessor::setSavedEditorSize(int width, int height) noexcept {
    savedEditorWidth.store(juce::jlimit(kMinEditorWidth, kMaxEditorWidth, width), std::memory_order_relaxed);
    savedEditorHeight.store(juce::jlimit(kMinEditorHeight, kMaxEditorHeight, height), std::memory_order_relaxed);
}

void YinYengAudioProcessor::resetParametersToDefault() {
    auto after = captureParameterSnapshot();
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        const auto* id = yinyeng::params::kAll[i];
        if (std::strcmp(id, yinyeng::params::kBypass) == 0)
            continue;
        if (const auto* parameter = parameters.getParameter(id))
            after.values[i] = parameter->convertFrom0to1(parameter->getDefaultValue());
    }
    auto afterSelection = capturePresetSelection();
    afterSelection.factoryApplied = false;
    afterSelection.userPresetName.clear();
    applyOrRecordSnapshot(after, activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0, afterSelection);
}

juce::File YinYengAudioProcessor::defaultUserPresetDirectory() {
    const auto overridePath = juce::SystemStats::getEnvironmentVariable("YINYENG_USER_PRESET_DIR", {});
    if (overridePath.isNotEmpty()) {
        if (overridePath.equalsIgnoreCase("none"))
            return {};
        return juce::File::isAbsolutePath(overridePath)
            ? juce::File(overridePath)
            : juce::File::getCurrentWorkingDirectory().getChildFile(overridePath);
    }
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("EON Audio")
        .getChildFile("YinYeng")
        .getChildFile("Presets");
}

void YinYengAudioProcessor::setUserPresetDirectory(juce::File directory) {
    const juce::ScopedLock lock(presetStateLock);
    userPresetDirectory = std::move(directory);
    userPresetListGeneration.fetch_add(1, std::memory_order_release);
}

void YinYengAudioProcessor::applyPreset(const yinyeng::presets::FactoryPreset& preset, int index) {
    auto after = captureParameterSnapshot();
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        const auto* id = yinyeng::params::kAll[i];
        if (std::strcmp(id, yinyeng::params::kYin) == 0) after.values[i] = preset.yin;
        else if (std::strcmp(id, yinyeng::params::kYang) == 0) after.values[i] = preset.yang;
        else if (std::strcmp(id, yinyeng::params::kInput) == 0) after.values[i] = preset.inputDb;
        else if (std::strcmp(id, yinyeng::params::kMix) == 0) after.values[i] = preset.mix;
        else if (std::strcmp(id, yinyeng::params::kOutput) == 0) after.values[i] = preset.outputDb;
        else if (std::strcmp(id, yinyeng::params::kAutoGain) == 0) after.values[i] = preset.autoGain ? 1.0f : 0.0f;
        else if (std::strcmp(id, yinyeng::params::kQuality) == 0) after.values[i] = static_cast<float>(preset.quality);
        else if (std::strcmp(id, yinyeng::params::kAnalogFinish) == 0) after.values[i] = 0.0f;
        else if (std::strcmp(id, yinyeng::params::kPunish) == 0) after.values[i] = 0.0f;
        // Factory presets store independent yin/yang values, so loading releases any link.
        else if (std::strcmp(id, yinyeng::params::kLink) == 0) after.values[i] = 0.0f;
    }
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager != nullptr && messageManager->isThisTheMessageThread()) {
        PresetSelection afterSelection;
        afterSelection.factoryApplied = true;
        afterSelection.factoryProgram = index;
        applyOrRecordSnapshot(after, activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0, afterSelection);
        return;
    }
    applySnapshot(after, activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0);
    currentProgram.store(index, std::memory_order_relaxed);
    factoryPresetApplied.store(true, std::memory_order_relaxed);
}

void YinYengAudioProcessor::setCurrentProgram(int index) {
    const auto presets = yinyeng::presets::all();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;
    applyPreset(presets[static_cast<std::size_t>(index)], index);
}

bool YinYengAudioProcessor::saveUserPreset(const juce::String& name, bool selectInPresetBrowser) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    juce::ValueTree preset("PRESET");
    preset.setProperty("name", trimmed, nullptr);
    for (const auto* id : yinyeng::params::kAll)
        preset.setProperty(id, getParam(parameters, id), nullptr);
    juce::File diskDir;
    {
        const juce::ScopedLock lock(presetStateLock);
        diskDir = userPresetDirectory;
    }
    if (diskDir != juce::File{}) {
        if (!diskDir.createDirectory().wasOk())
            return false;
        const auto baseName = presetFileNameFor(trimmed).dropLastCharacters(9); // strip ".yypreset"
        auto targetFile = diskDir.getChildFile(baseName + ".yypreset");
        for (int suffix = 2; targetFile.existsAsFile(); ++suffix) {
            const auto existing = loadPresetXmlFromFile(targetFile);
            if (!existing.isValid() || existing.getProperty("name").toString().trim() == trimmed)
                break;
            targetFile = diskDir.getChildFile(baseName + "_" + juce::String(suffix) + ".yypreset");
        }
        if (!writePresetAtomically(targetFile, preset))
            return false;
        for (const auto& existing : diskDir.findChildFiles(juce::File::findFiles, false, "*.yypreset")) {
            if (existing == targetFile)
                continue;
            const auto parsed = loadPresetXmlFromFile(existing);
            if (parsed.isValid() && parsed.getProperty("name").toString().trim() == trimmed)
                existing.deleteFile();
        }
    }
    {
        const juce::ScopedLock lock(presetStateLock);
        auto presetTree = parameters.state.getChildWithName("PRESETS");
        if (!presetTree.isValid()) {
            presetTree = juce::ValueTree("PRESETS");
            parameters.state.addChild(presetTree, -1, nullptr);
        }
        for (int index = presetTree.getNumChildren(); --index >= 0;) {
            if (presetTree.getChild(index).getProperty("name").toString().trim() == trimmed)
                presetTree.removeChild(index, nullptr);
        }
        presetTree.addChild(preset, -1, nullptr);
        selectedUserPresetName = selectInPresetBrowser ? trimmed : juce::String{};
        factoryPresetApplied.store(false, std::memory_order_relaxed);
        userPresetListGeneration.fetch_add(1, std::memory_order_release);
    }
    return true;
}

juce::String YinYengAudioProcessor::getSelectedUserPresetName() const {
    if (factoryPresetApplied.load(std::memory_order_relaxed))
        return {};
    const juce::ScopedLock lock(presetStateLock);
    return selectedUserPresetName;
}

void YinYengAudioProcessor::clearSelectedUserPreset(juce::StringRef name) {
    const juce::ScopedLock lock(presetStateLock);
    if (selectedUserPresetName == name)
        selectedUserPresetName.clear();
}

bool YinYengAudioProcessor::loadUserPreset(const juce::String& name) {
    const auto trimmed = name.trim();
    juce::ValueTree preset;
    if (!findUserPresetTree(trimmed, preset))
        return false;
    auto after = captureParameterSnapshot();
    // Bypass is a host-level switch; recalling a preset must not silence or un-silence the plugin.
    loadPresetSnapshot(parameters, preset, after);
    PresetSelection afterSelection;
    afterSelection.factoryProgram = currentProgram.load(std::memory_order_relaxed);
    afterSelection.userPresetName = trimmed;
    applyOrRecordSnapshot(after, activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0, afterSelection);
    return true;
}

bool YinYengAudioProcessor::readUserPresetSnapshot(const juce::String& name, ParameterSnapshot& out) const {
    juce::ValueTree preset;
    if (!findUserPresetTree(name.trim(), preset))
        return false;
    ParameterSnapshot snapshot;
    loadPresetSnapshot(parameters, preset, snapshot);
    out = snapshot;
    return true;
}

bool YinYengAudioProcessor::findUserPresetTree(const juce::String& trimmedName, juce::ValueTree& out) const {
    if (trimmedName.isEmpty())
        return false;
    juce::File diskDir;
    {
        const juce::ScopedLock lock(presetStateLock);
        diskDir = userPresetDirectory;
        if (const auto presetTree = parameters.state.getChildWithName("PRESETS"); presetTree.isValid()) {
            for (int index = 0; index < presetTree.getNumChildren(); ++index) {
                const auto child = presetTree.getChild(index);
                if (isNamedPreset(child, trimmedName)) {
                    out = child.createCopy();
                    break;
                }
            }
        }
    }
    return out.isValid() || findUserPresetOnDisk(diskDir, trimmedName, out);
}

bool YinYengAudioProcessor::deleteUserPreset(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    bool removed = false;
    bool diskFailed = false;
    juce::File diskDir;
    {
        const juce::ScopedLock lock(presetStateLock);
        diskDir = userPresetDirectory;
    }
    if (diskDir != juce::File{} && diskDir.isDirectory()) {
        for (const auto& file : diskDir.findChildFiles(juce::File::findFiles, false, "*.yypreset")) {
            const auto parsed = loadPresetXmlFromFile(file);
            if (isNamedPreset(parsed, trimmed)) {
                if (file.deleteFile())
                    removed = true;
                else
                    diskFailed = true;
            }
        }
    }
    {
        const juce::ScopedLock lock(presetStateLock);
        auto presetTree = parameters.state.getChildWithName("PRESETS");
        if (!diskFailed && presetTree.isValid()) {
            for (int index = presetTree.getNumChildren(); --index >= 0;) {
                const auto child = presetTree.getChild(index);
                if (isNamedPreset(child, trimmed)) {
                    presetTree.removeChild(index, nullptr);
                    removed = true;
                }
            }
        }
        if (removed && !diskFailed && selectedUserPresetName == trimmed)
            selectedUserPresetName.clear();
        if (removed)
            userPresetListGeneration.fetch_add(1, std::memory_order_release);
    }
    return removed && !diskFailed;
}

juce::StringArray YinYengAudioProcessor::listUserPresets() const {
    juce::StringArray names;
    juce::File diskDir;
    {
        const juce::ScopedLock lock(presetStateLock);
        const auto presetTree = parameters.state.getChildWithName("PRESETS");
        for (int index = 0; index < presetTree.getNumChildren(); ++index) {
            const auto preset = presetTree.getChild(index);
            if (preset.getType() == juce::Identifier("PRESET")) {
                const auto name = preset.getProperty("name").toString().trim();
                if (name.isNotEmpty() && !names.contains(name))
                    names.add(name);
            }
        }
        diskDir = userPresetDirectory;
    }
    if (diskDir != juce::File{} && diskDir.isDirectory()) {
        for (const auto& file : diskDir.findChildFiles(juce::File::findFiles, false, "*.yypreset")) {
            const auto parsed = loadPresetXmlFromFile(file);
            if (parsed.isValid()) {
                const auto name = parsed.getProperty("name").toString().trim();
                if (name.isNotEmpty() && !names.contains(name))
                    names.add(name);
            }
        }
    }
    names.sort(true);
    return names;
}

juce::ValueTree YinYengAudioProcessor::validatedState(const juce::ValueTree& state) const {
    auto sanitized = state.createCopy();
    if (!sanitized.getChildWithName("PRESETS").isValid())
        sanitized.addChild(juce::ValueTree("PRESETS"), -1, nullptr);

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
                          sanitizeParameterValue(*parameter, static_cast<float>(child.getProperty("value", fallback))),
                          nullptr);
    }

    for (const auto* id : yinyeng::params::kAll) {
        if (sanitized.hasProperty(id)) {
            if (const auto* parameter = parameters.getParameter(id)) {
                sanitized.setProperty(id,
                                      sanitizeParameterValue(*parameter, static_cast<float>(sanitized.getProperty(id))),
                                      nullptr);
            }
        }
    }
    for (auto presetTree : sanitized) {
        if (presetTree.getType() == juce::Identifier("PRESETS")) {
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
                        preset.setProperty(id, sanitizeParameterValue(*parameter, actual), nullptr);
                    }
                }
            }
        } else if (presetTree.getType() == juce::Identifier("AB_COMPARE")) {
            const auto slot = juce::jlimit(0, 1, sanitizeIntVar(presetTree.getProperty("activeSlot", 0), 0));
            presetTree.setProperty("activeSlot", slot, nullptr);
            for (int index = presetTree.getNumChildren(); --index >= 0;) {
                auto entry = presetTree.getChild(index);
                if (entry.getType() != juce::Identifier("SLOT")) {
                    presetTree.removeChild(index, nullptr);
                    continue;
                }
                const auto slotIndex = sanitizeIntVar(entry.getProperty("index", -1), -1);
                if (slotIndex != 0 && slotIndex != 1) {
                    presetTree.removeChild(index, nullptr);
                    continue;
                }
                entry.setProperty("index", slotIndex, nullptr);
                for (const auto* id : yinyeng::params::kAll) {
                    if (const auto* parameter = parameters.getParameter(id)) {
                        const auto fallback = parameter->convertFrom0to1(parameter->getDefaultValue());
                        const auto actual = static_cast<float>(entry.getProperty(id, fallback));
                        entry.setProperty(id, sanitizeParameterValue(*parameter, actual), nullptr);
                    }
                }
            }
        }
    }
    const auto programCount = static_cast<int>(yinyeng::presets::all().size());
    sanitized.setProperty("selectedFactoryPreset",
                          juce::jlimit(0, juce::jmax(0, programCount - 1),
                                       sanitizeIntVar(sanitized.getProperty("selectedFactoryPreset", 0), 0)),
                          nullptr);
    sanitized.setProperty("factoryPresetApplied",
                          sanitizeBoolVar(sanitized.getProperty("factoryPresetApplied", false)), nullptr);
    sanitized.setProperty("editorWidth",
                          juce::jlimit(kMinEditorWidth, kMaxEditorWidth,
                                       sanitizeIntVar(sanitized.getProperty("editorWidth", kMinEditorWidth),
                                                      kMinEditorWidth)),
                          nullptr);
    sanitized.setProperty("editorHeight",
                          juce::jlimit(kMinEditorHeight, kMaxEditorHeight,
                                       sanitizeIntVar(sanitized.getProperty("editorHeight", kMinEditorHeight),
                                                      kMinEditorHeight)),
                          nullptr);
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
        const auto savedProgram = currentProgram.load(std::memory_order_relaxed);
        const auto savedFactoryApplied = factoryPresetApplied.load(std::memory_order_relaxed);
        state.setProperty("selectedFactoryPreset", savedProgram, nullptr);
        state.setProperty("factoryPresetApplied", savedFactoryApplied, nullptr);
        state.setProperty("selectedUserPresetName",
                          savedFactoryApplied ? juce::String{} : selectedUserPresetName, nullptr);
        state.setProperty("editorWidth", savedEditorWidth.load(std::memory_order_relaxed), nullptr);
        state.setProperty("editorHeight", savedEditorHeight.load(std::memory_order_relaxed), nullptr);
        if (!state.getChildWithName("PRESETS").isValid())
            state.addChild(juce::ValueTree("PRESETS"), -1, nullptr);
        if (auto existingAB = state.getChildWithName("AB_COMPARE"); existingAB.isValid())
            state.removeChild(existingAB, nullptr);
        juce::ValueTree abTree("AB_COMPARE");
        abTree.setProperty("activeSlot", activeABSlot.load(std::memory_order_relaxed) == 1 ? 1 : 0, nullptr);
        for (int slotIndex = 0; slotIndex < 2; ++slotIndex) {
            const auto& snap = abSnapshots[static_cast<std::size_t>(slotIndex)];
            if (!snap.valid)
                continue;
            juce::ValueTree slot("SLOT");
            slot.setProperty("index", slotIndex, nullptr);
            for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i)
                slot.setProperty(yinyeng::params::kAll[i], snap.values[i], nullptr);
            abTree.addChild(slot, -1, nullptr);
        }
        state.addChild(abTree, -1, nullptr);
        if (const auto xml = state.createXml())
            copyXmlToBinary(*xml, destinationData);
    }
}

void YinYengAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (const auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr) {
        const auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid() && state.getType() == parameters.state.getType()) {
            const auto sanitized = validatedState(state);
            const auto restoredFactoryApplied = static_cast<bool>(sanitized.getProperty("factoryPresetApplied", false));
            const auto restoredProgram = juce::jlimit(0, getNumPrograms() - 1,
                                                      static_cast<int>(sanitized.getProperty("selectedFactoryPreset", 0)));
            const auto restoredUserPresetName = restoredFactoryApplied
                ? juce::String{}
                : sanitized.getProperty("selectedUserPresetName", "").toString().trim();
            auto restoredPresetName = juce::String{};
            if (restoredUserPresetName.isNotEmpty()) {
                bool found = false;
                if (const auto presetTree = sanitized.getChildWithName("PRESETS"); presetTree.isValid()) {
                    for (const auto preset : presetTree) {
                        if (isNamedPreset(preset, restoredUserPresetName)) {
                            found = true;
                            break;
                        }
                    }
                }
                if (!found) {
                    juce::File diskDir;
                    {
                        const juce::ScopedLock lock(presetStateLock);
                        diskDir = userPresetDirectory;
                    }
                    juce::ValueTree diskPreset;
                    found = findUserPresetOnDisk(diskDir, restoredUserPresetName, diskPreset);
                }
                if (found)
                    restoredPresetName = restoredUserPresetName;
            }
            {
                const juce::ScopedLock lock(presetStateLock);
                parameters.replaceState(sanitized);
                abSnapshots = {};
                int restoredSlot = 0;
                if (const auto abTree = sanitized.getChildWithName("AB_COMPARE"); abTree.isValid()) {
                    restoredSlot = juce::jlimit(0, 1, static_cast<int>(abTree.getProperty("activeSlot", 0)));
                    for (const auto entry : abTree) {
                        if (entry.getType() != juce::Identifier("SLOT"))
                            continue;
                        const auto slotIndex = static_cast<int>(entry.getProperty("index", -1));
                        if (slotIndex != 0 && slotIndex != 1)
                            continue;
                        auto& snap = abSnapshots[static_cast<std::size_t>(slotIndex)];
                        for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
                            const auto* id = yinyeng::params::kAll[i];
                            const auto fallback = getParam(parameters, id);
                            snap.values[i] = static_cast<float>(entry.getProperty(id, fallback));
                        }
                        snap.valid = true;
                    }
                }
                activeABSlot.store(restoredSlot, std::memory_order_relaxed);
                selectedUserPresetName = restoredPresetName;
                savedEditorWidth.store(juce::jlimit(kMinEditorWidth, kMaxEditorWidth,
                                                    static_cast<int>(sanitized.getProperty("editorWidth", kMinEditorWidth))),
                                       std::memory_order_relaxed);
                savedEditorHeight.store(juce::jlimit(kMinEditorHeight, kMaxEditorHeight,
                                                     static_cast<int>(sanitized.getProperty("editorHeight", kMinEditorHeight))),
                                        std::memory_order_relaxed);
                currentProgram.store(restoredProgram, std::memory_order_relaxed);
                factoryPresetApplied.store(restoredFactoryApplied, std::memory_order_relaxed);
                userPresetListGeneration.fetch_add(1, std::memory_order_release);
            }
            pendingUndoClearGeneration.fetch_add(1, std::memory_order_release);
            if (const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
                messageManager != nullptr && messageManager->isThisTheMessageThread())
                flushPendingUndoClear();
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new YinYengAudioProcessor();
}
