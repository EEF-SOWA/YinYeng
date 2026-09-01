#include "DSP/YinYengDSP.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace {
static_assert(std::endian::native == std::endian::little,
              "YinYengQualityRender currently writes little-endian WAV only");

struct Options {
    std::filesystem::path output;
    std::string fixture;
    double sampleRate = 48000.0;
    std::size_t durationSamples = 0;
    std::vector<std::size_t> blockPattern;
    float frequencyHz = 0.0f;
    float amplitude = 1.0f;
    float decayPerDuration = 3.0f;
    yinyeng::Parameters parameters;
};

std::unordered_map<std::string, std::string> parseArguments(int argc, char** argv) {
    std::unordered_map<std::string, std::string> result;
    for (int index = 1; index < argc; index += 2) {
        if (index + 1 >= argc || std::string_view(argv[index]).substr(0, 2) != "--")
            throw std::runtime_error("arguments must be --name value pairs");
        result.emplace(std::string(argv[index] + 2), argv[index + 1]);
    }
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
    options.fixture = required(values, "fixture");
    options.sampleRate = parseNumber<double>(values, "sample-rate", 48000.0);
    options.durationSamples = parseNumber<std::size_t>(values, "duration-samples", 0);
    options.blockPattern = parseBlockPattern(required(values, "block-pattern"));
    options.frequencyHz = parseNumber<float>(values, "frequency-hz", 0.0f);
    options.amplitude = parseNumber<float>(values, "amplitude", 1.0f);
    options.decayPerDuration = parseNumber<float>(values, "decay-per-duration", 3.0f);
    options.parameters.yin = parseNumber<float>(values, "yin", 0.0f);
    options.parameters.yang = parseNumber<float>(values, "yang", 0.0f);
    options.parameters.inputDb = parseNumber<float>(values, "input-db", 0.0f);
    options.parameters.mix = parseNumber<float>(values, "mix", 1.0f);
    options.parameters.outputDb = parseNumber<float>(values, "output-db", 0.0f);
    options.parameters.autoGain = parseBool(values, "auto-gain", false);
    options.parameters.bypass = parseBool(values, "bypass", false);

    if (options.sampleRate < 8000.0 || options.sampleRate > 768000.0)
        throw std::runtime_error("sample rate is outside the supported quality-test range");
    if (options.durationSamples == 0 || options.durationSamples > 10'000'000)
        throw std::runtime_error("duration is outside the supported quality-test range");
    if (options.fixture != "silence" && options.fixture != "nonfinite"
        && options.fixture != "sine" && options.fixture != "decaying_sine")
        throw std::runtime_error("unsupported fixture: " + options.fixture);
    if ((options.fixture == "sine" || options.fixture == "decaying_sine")
        && (options.frequencyHz <= 0.0f || options.frequencyHz >= options.sampleRate * 0.5))
        throw std::runtime_error("fixture frequency must be between 0 and Nyquist");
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

    const auto angular = 2.0 * std::numbers::pi_v<double> * options.frequencyHz / options.sampleRate;
    for (std::size_t index = 0; index < signal.size(); ++index) {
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
                   const std::vector<float>& signal) {
    const auto dataBytes64 = static_cast<std::uint64_t>(signal.size()) * sizeof(float);
    if (dataBytes64 > std::numeric_limits<std::uint32_t>::max() - 36u)
        throw std::runtime_error("render is too large for RIFF/WAV");
    const auto dataBytes = static_cast<std::uint32_t>(dataBytes64);
    const auto riffBytes = 36u + dataBytes;
    const std::uint16_t format = 3;
    const std::uint16_t channels = 1;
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
    stream.write(reinterpret_cast<const char*>(signal.data()), static_cast<std::streamsize>(dataBytes));
    if (!stream)
        throw std::runtime_error("failed while writing output WAV: " + output.string());
}

void render(const Options& options) {
    auto left = makeFixture(options);
    auto right = left;
    yinyeng::Processor processor;
    const auto maxBlock = *std::max_element(options.blockPattern.begin(), options.blockPattern.end());
    processor.prepare(options.sampleRate, maxBlock);
    processor.setParameters(options.parameters);

    std::size_t offset = 0;
    std::size_t blockIndex = 0;
    while (offset < left.size()) {
        const auto requested = options.blockPattern[blockIndex % options.blockPattern.size()];
        const auto count = std::min(requested, left.size() - offset);
        processor.processStereo(left.data() + offset, right.data() + offset, count);
        offset += count;
        ++blockIndex;
    }
    writeFloatWav(options.output, static_cast<std::uint32_t>(std::llround(options.sampleRate)), left);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto options = makeOptions(argc, argv);
        render(options);
        std::cout << "rendered " << options.durationSamples << " samples to " << options.output << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "YinYengQualityRender: " << error.what() << '\n';
        return 2;
    }
}
