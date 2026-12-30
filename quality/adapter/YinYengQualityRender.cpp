#include "DSP/YinYengDSP.h"
#ifndef YINYENG_RENDER_PLUGIN
#define YINYENG_RENDER_PLUGIN 0
#endif
#if YINYENG_RENDER_PLUGIN
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#endif

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
static_assert(std::endian::native == std::endian::little,
              "YinYengQualityRender currently writes little-endian WAV only");

struct Options {
    std::filesystem::path output;
    std::filesystem::path input;
    std::string fixture;
    double sampleRate = 48000.0;
    std::size_t durationSamples = 0;
    std::size_t startSamples = 0;
    std::vector<std::size_t> blockPattern;
    float frequencyHz = 0.0f;
    float frequency2Hz = 0.0f;
    float amplitude = 1.0f;
    float decayPerDuration = 3.0f;
    int quality = 1;
    yinyeng::Parameters parameters;
};

std::unordered_map<std::string, std::string> parseArguments(int argc, char** argv) {
    std::unordered_map<std::string, std::string> result;
    for (int index = 1; index < argc; index += 2) {
        if (index + 1 >= argc || std::string_view(argv[index]).substr(0, 2) != "--")
            throw std::runtime_error("arguments must be --name value pairs");
        const auto [it, inserted] = result.emplace(std::string(argv[index] + 2), argv[index + 1]);
        if (!inserted)
            throw std::runtime_error("duplicate argument --" + it->first);
    }
    // An unknown switch used to be ignored silently, so a typo'd or
    // unsupported name rendered a different signal than the caller asked for
    // and the two "variants" compared as a null result. Reject it instead.
    static const std::unordered_set<std::string> known {
        "output", "input", "fixture", "sample-rate", "duration-samples",
        "start-samples", "block-pattern", "frequency-hz",
        "frequency2-hz", "amplitude", "decay-per-duration", "quality", "yin",
        "yang", "input-db", "mix", "output-db", "auto-gain", "bypass", "antialias"
    };
    for (const auto& entry : result)
        if (known.find(entry.first) == known.end())
            throw std::runtime_error("unknown argument --" + entry.first
                                     + " (a typo would silently render a different signal)");
    return result;
}

template <typename Number>
Number parseNumber(const std::unordered_map<std::string, std::string>& values,
                   const std::string& key,
                   Number fallback) {
    const auto found = values.find(key);
    if (found == values.end())
        return fallback;
    if constexpr (std::is_integral_v<Number>) {
        Number parsed {};
        const auto* begin = found->second.data();
        const auto* end = begin + found->second.size();
        const auto result = std::from_chars(begin, end, parsed);
        if (result.ec != std::errc{} || result.ptr != end)
            throw std::runtime_error("invalid integer for --" + key);
        return parsed;
    } else {
        std::size_t consumed = 0;
        const auto parsed = std::stod(found->second, &consumed);
        if (consumed != found->second.size() || !std::isfinite(parsed))
            throw std::runtime_error("invalid number for --" + key);
        return static_cast<Number>(parsed);
    }
}

std::string required(const std::unordered_map<std::string, std::string>& values,
                     const std::string& key) {
    const auto found = values.find(key);
    if (found == values.end() || found->second.empty())
        throw std::runtime_error("missing --" + key);
    return found->second;
}

bool parseBool(const std::unordered_map<std::string, std::string>& values,
               const std::string& key,
               bool fallback) {
    const auto found = values.find(key);
    if (found == values.end())
        return fallback;
    if (found->second == "true" || found->second == "1")
        return true;
    if (found->second == "false" || found->second == "0")
        return false;
    throw std::runtime_error("invalid boolean for --" + key);
}

std::vector<std::size_t> parseBlockPattern(const std::string& text) {
    std::vector<std::size_t> result;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto separator = text.find(',', start);
        const auto part = text.substr(start, separator == std::string::npos ? separator : separator - start);
        std::size_t value {};
        const auto parsed = std::from_chars(part.data(), part.data() + part.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size()
            || value == 0 || value > 65536)
            throw std::runtime_error("invalid --block-pattern");
        result.push_back(value);
        if (separator == std::string::npos)
            break;
        start = separator + 1;
    }
    if (result.empty())
        throw std::runtime_error("empty --block-pattern");
    return result;
}

Options makeOptions(int argc, char** argv) {
    const auto values = parseArguments(argc, argv);
    Options options;
    options.output = required(values, "output");
    if (const auto input = values.find("input"); input != values.end())
        options.input = input->second;
    if (const auto fixture = values.find("fixture"); fixture != values.end())
        options.fixture = fixture->second;
    if (options.input.empty() && options.fixture.empty())
        throw std::runtime_error("missing --fixture or --input");
    if (!options.input.empty() && !options.fixture.empty())
        throw std::runtime_error("use either --fixture or --input, not both");
    options.sampleRate = parseNumber<double>(values, "sample-rate", 48000.0);
    options.durationSamples = parseNumber<std::size_t>(values, "duration-samples", 0);
    options.startSamples = parseNumber<std::size_t>(values, "start-samples", 0);
    options.blockPattern = parseBlockPattern(required(values, "block-pattern"));
    options.frequencyHz = parseNumber<float>(values, "frequency-hz", 0.0f);
    options.frequency2Hz = parseNumber<float>(values, "frequency2-hz", 0.0f);
    options.amplitude = parseNumber<float>(values, "amplitude", 1.0f);
    options.decayPerDuration = parseNumber<float>(values, "decay-per-duration", 3.0f);
    options.quality = parseNumber<int>(values, "quality", 1);
    options.parameters.yin = parseNumber<float>(values, "yin", 0.0f);
    options.parameters.yang = parseNumber<float>(values, "yang", 0.0f);
    options.parameters.inputDb = parseNumber<float>(values, "input-db", 0.0f);
    options.parameters.mix = parseNumber<float>(values, "mix", 1.0f);
    options.parameters.outputDb = parseNumber<float>(values, "output-db", 0.0f);
    options.parameters.autoGain = parseBool(values, "auto-gain", false);
    options.parameters.bypass = parseBool(values, "bypass", false);
    // Stage isolation switch: antiderivative antialiasing is on by default and
    // is a public parameter field, so the harness can render the direct
    // evaluation path to separate shaper/bias behaviour from ADAA behaviour.
    options.parameters.antialias = parseBool(values, "antialias", true);
#if YINYENG_RENDER_PLUGIN
    // The plug-in path drives the processor through the APVTS, so any field
    // without a public parameter is dropped. Refuse instead of rendering a
    // different signal than the caller asked for: a silently ignored switch
    // produced two identical renders that looked like a null result.
    if (values.find("antialias") != values.end())
        throw std::runtime_error("--antialias has no public parameter and is ignored by the "
                                 "plug-in renderer build; configure with "
                                 "-DYINYENG_BUILD_PLUGIN=OFF for a DSP-only renderer");
#endif

    if (options.sampleRate < 8000.0 || options.sampleRate > 768000.0)
        throw std::runtime_error("sample rate is outside the supported quality-test range");
    if (options.input.empty() && (options.durationSamples == 0 || options.durationSamples > 10'000'000))
        throw std::runtime_error("duration is outside the supported quality-test range");
    if (options.durationSamples > 10'000'000)
        throw std::runtime_error("duration is outside the supported quality-test range");
    if (options.quality < 0 || options.quality > 2)
        throw std::runtime_error("quality must be 0 (Eco), 1 (Normal), or 2 (High)");
    if (options.input.empty() && options.fixture != "silence" && options.fixture != "nonfinite"
        && options.fixture != "sine" && options.fixture != "decaying_sine"
        && options.fixture != "two_tone"
        && options.fixture != "vocal" && options.fixture != "kick"
        && options.fixture != "snare" && options.fixture != "drumbus")
        throw std::runtime_error("unsupported fixture: " + options.fixture);
    if (options.input.empty() && (options.fixture == "sine" || options.fixture == "decaying_sine"
         || options.fixture == "two_tone")
        && (options.frequencyHz <= 0.0f || options.frequencyHz >= options.sampleRate * 0.5))
        throw std::runtime_error("fixture frequency must be between 0 and Nyquist");
    if (options.input.empty() && options.fixture == "two_tone"
        && (options.frequency2Hz <= 0.0f || options.frequency2Hz >= options.sampleRate * 0.5))
        throw std::runtime_error("second fixture frequency must be between 0 and Nyquist");
    return options;
}

std::vector<float> makeFixture(const Options& options) {
    std::vector<float> signal(options.durationSamples, 0.0f);
    if (options.fixture == "nonfinite") {
        signal[0] = std::numeric_limits<float>::quiet_NaN();
        if (signal.size() > 1)
            signal[1] = std::numeric_limits<float>::infinity();
        if (signal.size() > 2)
            signal[2] = -std::numeric_limits<float>::infinity();
        if (signal.size() > 3)
            signal[3] = 0.25f;
        return signal;
    }
    if (options.fixture == "silence")
        return signal;

    if (options.fixture == "vocal" || options.fixture == "kick"
        || options.fixture == "snare" || options.fixture == "drumbus") {
        std::uint32_t noiseState = 0x1234567u;
        const auto noise = [&noiseState]() noexcept {
            noiseState = noiseState * 1664525u + 1013904223u;
            return static_cast<float>((noiseState >> 9) & 0x7fffff) / 4194304.0f - 1.0f;
        };
        const auto sineAt = [&options](double frequencyHz, std::size_t index) noexcept {
            return std::sin(2.0 * std::numbers::pi_v<double> * frequencyHz
                            * static_cast<double>(index) / options.sampleRate);
        };

        for (std::size_t index = 0; index < signal.size(); ++index) {
            const auto time = static_cast<double>(index) / options.sampleRate;
            float value = 0.0f;
            if (options.fixture == "vocal") {
                const auto vibrato = 1.0 + 0.01 * sineAt(5.5, index);
                value = 0.34f * static_cast<float>(
                    std::sin(2.0 * std::numbers::pi_v<double> * 196.0 * vibrato * time)
                    + 0.45 * std::sin(2.0 * std::numbers::pi_v<double> * 1180.0 * time));
            } else if (options.fixture == "kick") {
                const auto phase = std::fmod(time, 0.25);
                const auto envelope = std::exp(-phase * 26.0);
                const auto frequency = 52.0 + 90.0 * std::exp(-phase * 45.0);
                value = 0.62f * static_cast<float>(envelope
                    * std::sin(2.0 * std::numbers::pi_v<double> * frequency * phase));
            } else if (options.fixture == "snare") {
                const auto phase = std::fmod(time, 0.25);
                const auto envelope = std::exp(-phase * 34.0);
                value = static_cast<float>(envelope)
                      * (0.30f * static_cast<float>(std::sin(
                            2.0 * std::numbers::pi_v<double> * 190.0 * phase))
                         + 0.34f * noise());
            } else {
                const auto phase = std::fmod(time, 0.25);
                const auto kickEnvelope = std::exp(-phase * 24.0);
                const auto snarePhase = std::fmod(time + 0.125, 0.25);
                const auto snareEnvelope = std::exp(-snarePhase * 32.0);
                const auto hatEnvelope = std::exp(-std::fmod(time, 0.125) * 90.0);
                value = 0.40f * static_cast<float>(kickEnvelope
                            * std::sin(2.0 * std::numbers::pi_v<double> * 58.0 * phase))
                      + 0.26f * static_cast<float>(snareEnvelope) * noise()
                      + 0.12f * static_cast<float>(hatEnvelope) * noise();
            }
            signal[index] = options.amplitude * value;
        }
        return signal;
    }

    const auto angular = 2.0 * std::numbers::pi_v<double> * options.frequencyHz / options.sampleRate;
    const auto angular2 = 2.0 * std::numbers::pi_v<double> * options.frequency2Hz / options.sampleRate;
    for (std::size_t index = 0; index < signal.size(); ++index) {
        if (options.fixture == "two_tone") {
            signal[index] = options.amplitude
                          * static_cast<float>(std::sin(angular * static_cast<double>(index))
                                               + std::sin(angular2 * static_cast<double>(index)));
            continue;
        }
        const auto envelope = options.fixture == "decaying_sine"
            ? std::exp(-static_cast<double>(options.decayPerDuration)
                       * static_cast<double>(index) / static_cast<double>(signal.size()))
            : 1.0;
        signal[index] = options.amplitude
                      * static_cast<float>(envelope * std::sin(angular * static_cast<double>(index)));
    }
    return signal;
}

template <typename Value>
void writeBinary(std::ofstream& stream, const Value& value) {
    stream.write(reinterpret_cast<const char*>(&value), sizeof(Value));
}

void writeFloatWav(const std::filesystem::path& output,
                   std::uint32_t sampleRate,
                   const std::vector<std::vector<float>>& signals) {
    if (signals.empty() || signals.size() > 2 || signals.front().empty())
        throw std::runtime_error("output WAV requires one or two non-empty channels");
    const auto frames = signals.front().size();
    if (std::any_of(signals.begin(), signals.end(), [frames](const auto& signal) {
            return signal.size() != frames;
        }))
        throw std::runtime_error("output WAV channels have unequal lengths");
    const auto dataBytes64 = static_cast<std::uint64_t>(frames) * signals.size() * sizeof(float);
    if (dataBytes64 > std::numeric_limits<std::uint32_t>::max() - 36u)
        throw std::runtime_error("render is too large for RIFF/WAV");
    const auto dataBytes = static_cast<std::uint32_t>(dataBytes64);
    const auto riffBytes = 36u + dataBytes;
    const std::uint16_t format = 3;
    const auto channels = static_cast<std::uint16_t>(signals.size());
    const std::uint16_t bitsPerSample = 32;
    const std::uint16_t blockAlign = channels * sizeof(float);
    const std::uint32_t byteRate = sampleRate * blockAlign;
    const std::uint32_t fmtBytes = 16;

    if (!output.parent_path().empty())
        std::filesystem::create_directories(output.parent_path());
    std::ofstream stream(output, std::ios::binary);
    if (!stream)
        throw std::runtime_error("cannot open output WAV: " + output.string());
    stream.write("RIFF", 4);
    writeBinary(stream, riffBytes);
    stream.write("WAVEfmt ", 8);
    writeBinary(stream, fmtBytes);
    writeBinary(stream, format);
    writeBinary(stream, channels);
    writeBinary(stream, sampleRate);
    writeBinary(stream, byteRate);
    writeBinary(stream, blockAlign);
    writeBinary(stream, bitsPerSample);
    stream.write("data", 4);
    writeBinary(stream, dataBytes);
    std::vector<float> interleaved(frames * signals.size());
    for (std::size_t frame = 0; frame < frames; ++frame)
        for (std::size_t channel = 0; channel < signals.size(); ++channel)
            interleaved[frame * signals.size() + channel] = signals[channel][frame];
    stream.write(reinterpret_cast<const char*>(interleaved.data()), static_cast<std::streamsize>(dataBytes));
    if (!stream)
        throw std::runtime_error("failed while writing output WAV: " + output.string());
}

struct AudioData {
    double sampleRate = 48000.0;
    std::vector<float> left;
    std::vector<float> right;
    std::size_t outputChannels = 1;
};

AudioData loadAudio(const Options& options) {
    if (options.input.empty()) {
        auto left = makeFixture(options);
        return { options.sampleRate, left, left, 1 };
    }
#if YINYENG_RENDER_PLUGIN
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(
        formats.createReaderFor(juce::File(options.input.string())));
    if (reader == nullptr)
        throw std::runtime_error("cannot decode input audio: " + options.input.string());
    if (reader->numChannels < 1 || reader->numChannels > 2)
        throw std::runtime_error("input audio must contain one or two channels");
    if (reader->sampleRate < 8000.0 || reader->sampleRate > 768000.0)
        throw std::runtime_error("input sample rate is outside the supported range");
    if (options.startSamples > static_cast<std::size_t>(std::numeric_limits<juce::int64>::max()))
        throw std::runtime_error("input start exceeds supported sample offset");
    const auto start = static_cast<juce::int64>(options.startSamples);
    if (start >= reader->lengthInSamples)
        throw std::runtime_error("input start is beyond the end of the file");
    const auto available = static_cast<std::size_t>(reader->lengthInSamples - start);
    const auto frames = options.durationSamples == 0
        ? available
        : std::min(options.durationSamples, available);
    if (frames > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::runtime_error("input duration exceeds JUCE AudioBuffer frame limit");
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), static_cast<int>(frames));
    if (!reader->read(&buffer, 0, static_cast<int>(frames), start, true, true))
        throw std::runtime_error("failed while decoding input audio: " + options.input.string());
    std::vector<float> left(frames);
    std::copy_n(buffer.getReadPointer(0), frames, left.data());
    auto right = left;
    if (reader->numChannels == 2)
        std::copy_n(buffer.getReadPointer(1), frames, right.data());
    return { reader->sampleRate, std::move(left), std::move(right), reader->numChannels };
#else
    throw std::runtime_error("--input requires a plug-in renderer build");
#endif
}

void render(const Options& options) {
    auto audio = loadAudio(options);
    auto& left = audio.left;
    auto& right = audio.right;
    const auto maxBlock = *std::max_element(options.blockPattern.begin(), options.blockPattern.end());
#if YINYENG_RENDER_PLUGIN
    YinYengAudioProcessor processor;
    const auto setParameter = [&processor](const char* id, float plainValue) {
        auto* parameter = processor.parameters.getParameter(id);
        if (parameter == nullptr)
            throw std::runtime_error(std::string("missing plug-in parameter: ") + id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(plainValue));
    };
    setParameter("yin", options.parameters.yin);
    setParameter("yang", options.parameters.yang);
    setParameter("input", options.parameters.inputDb);
    setParameter("mix", options.parameters.mix);
    setParameter("output", options.parameters.outputDb);
    setParameter("autoGain", options.parameters.autoGain ? 1.0f : 0.0f);
    setParameter("bypass", options.parameters.bypass ? 1.0f : 0.0f);
    setParameter("quality", static_cast<float>(options.quality));
    processor.prepareToPlay(audio.sampleRate, static_cast<int>(maxBlock));
#else
    yinyeng::Processor processor;
    processor.prepare(audio.sampleRate, maxBlock);
    processor.setParameters(options.parameters);
#endif

    std::size_t offset = 0;
    std::size_t blockIndex = 0;
    while (offset < left.size()) {
        const auto requested = options.blockPattern[blockIndex % options.blockPattern.size()];
        const auto count = std::min(requested, left.size() - offset);
#if YINYENG_RENDER_PLUGIN
        juce::AudioBuffer<float> block(2, static_cast<int>(count));
        block.copyFrom(0, 0, left.data() + offset, static_cast<int>(count));
        block.copyFrom(1, 0, right.data() + offset, static_cast<int>(count));
        juce::MidiBuffer midi;
        processor.processBlock(block, midi);
        std::copy_n(block.getReadPointer(0), count, left.data() + offset);
        std::copy_n(block.getReadPointer(1), count, right.data() + offset);
#else
        processor.processStereo(left.data() + offset, right.data() + offset, count);
#endif
        offset += count;
        ++blockIndex;
    }
#if YINYENG_RENDER_PLUGIN
    processor.releaseResources();
#endif
    std::vector<std::vector<float>> outputChannels { std::move(left) };
    if (audio.outputChannels == 2)
        outputChannels.push_back(std::move(right));
    writeFloatWav(options.output, static_cast<std::uint32_t>(std::llround(audio.sampleRate)), outputChannels);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto options = makeOptions(argc, argv);
        render(options);
        std::cout << "rendered audio to " << options.output << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "YinYengQualityRender: " << error.what() << '\n';
        return 2;
    }
}
