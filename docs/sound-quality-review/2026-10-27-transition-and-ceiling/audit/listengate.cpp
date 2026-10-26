// Listening-gate renderer for the 2026-10-27 sound-quality holds.
//
// Drives the shipped plug-in through its APVTS so the files a human hears are
// the real signal path (tier switching, latency compensation, bypass blend),
// not a DSP-only approximation. Every render is deterministic: the programme
// material is synthesised from a fixed chord bed plus a seeded noise
// percussive layer, so an A/B pair differs only where the code changed.
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <algorithm>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string scenario;
    juce::File output;
    double sampleRate = 48000.0;
    double seconds = 12.0;
};

[[noreturn]] void fail(const std::string& message) {
    std::fprintf(stderr, "error: %s\n", message.c_str());
    std::exit(1);
}

void setParam(juce::AudioProcessor& processor, const char* id, float value) {
    for (auto* parameter : processor.getParameters()) {
        // Match on the stable parameter id; the display name is localisable.
        auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter);
        if (identified == nullptr || identified->paramID != id)
            continue;
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
        return;
    }
    fail(std::string("missing parameter ") + id);
}

// Deterministic programme: a five-note chord bed (sustained level cues) plus a
// seeded noise percussive layer through a fixed one-pole (transient cues).
std::vector<float> makeProgramme(double sampleRate, double seconds, float peak) {
    const auto total = static_cast<std::size_t>(sampleRate * seconds);
    std::vector<float> mono(total, 0.0f);
    const double notes[] = { 130.81, 196.00, 261.63, 329.63, 392.00 };
    std::uint32_t noiseState = 0x9e3779b9u;
    const auto noise = [&noiseState]() noexcept {
        noiseState = noiseState * 1664525u + 1013904223u;
        return static_cast<float>((noiseState >> 9) & 0x7fffff) / 4194304.0f - 1.0f;
    };
    float lowpass = 0.0f;
    for (std::size_t index = 0; index < total; ++index) {
        const auto time = static_cast<double>(index) / sampleRate;
        float value = 0.0f;
        for (auto frequency : notes)
            value += static_cast<float>(std::sin(2.0 * std::numbers::pi_v<double> * frequency * time)) * 0.06f;
        const auto beatPhase = std::fmod(time, 0.5);
        const auto hit = beatPhase < 0.09 ? std::exp(-beatPhase * 55.0) : 0.0;
        lowpass = lowpass * 0.55f + noise() * 0.45f;
        value += static_cast<float>(hit) * lowpass;
        mono[index] = value;
    }
    float maximum = 1e-9f;
    for (auto sample : mono)
        maximum = juce::jmax(maximum, std::abs(sample));
    const auto gain = peak / maximum;
    for (auto& sample : mono)
        sample *= gain;
    return mono;
}

struct Verdict {
    double peak = 0.0;
    double rms = 0.0;
    double earlyRms = 0.0;
    double lateRms = 0.0;
    double windowBefore = 0.0;
    double windowDuring = 0.0;
    double windowAfter = 0.0;
};

Verdict render(const Options& options, const std::string& scenario, juce::AudioBuffer<float>& result) {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    if (processor == nullptr)
        fail("createPluginFilter returned null");

    constexpr int blockSize = 64; // the T10 reference buffer size
    const auto blockSamples = static_cast<std::size_t>(blockSize);
    const auto total = static_cast<std::size_t>(options.sampleRate * options.seconds);
    auto programme = makeProgramme(options.sampleRate, options.seconds, 0.999f);

    float yin = 0.0f, yang = 0.0f, mix = 1.0f;
    int startQuality = 1, endQuality = 1;
    const auto switchAt = total / 2;
    bool doSwitch = false;

    if (scenario == "dry-unity") {
        // 0 dBFS programme with both macros at zero: the dry branch alone.
        yin = 0.0f; yang = 0.0f; mix = 1.0f;
    } else if (scenario == "dry-unity-normal") {
        // Same, at a normal operating level: the ceiling never engages, so
        // this pair has to be identical between builds (control).
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.0f; yang = 0.0f; mix = 1.0f;
    } else if (scenario == "colour-control") {
        // Represented product setting at a normal level. The residual ceiling
        // only engages near the 0.98 bound, so this pair must stay identical.
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.7f; yang = 0.9f; mix = 1.0f;
    } else if (scenario == "colour-hot") {
        // Hot programme where the residual ceiling does engage: the render the
        // colour judgement has to be made on.
        yin = 0.7f; yang = 0.9f; mix = 1.0f;
    } else if (scenario == "switch-up") {
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.7f; yang = 0.9f;
        startQuality = 1; endQuality = 2; doSwitch = true;
    } else if (scenario == "switch-down") {
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.7f; yang = 0.9f;
        startQuality = 2; endQuality = 1; doSwitch = true;
    } else if (scenario == "ref-dry") {
        // Control render: identical programme and macros, but no tier switch.
        // switch-dry minus ref-dry isolates the crossfade artifact exactly,
        // because at zero macros both tiers output the same dry signal.
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.0f; yang = 0.0f;
        startQuality = 1; endQuality = 1;
    } else if (scenario == "ref-high") {
        // Steady-state High tier with zero macros: same dry signal as ref-dry,
        // so any delay between the two renders is a tier latency mismatch.
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.0f; yang = 0.0f;
        startQuality = 2; endQuality = 2;
    } else if (scenario == "switch-dry") {
        // Macros at zero: the tier switch must be inaudible if the fade is
        // clean, because both tiers then output the same dry signal.
        programme = makeProgramme(options.sampleRate, options.seconds, 0.25f);
        yin = 0.0f; yang = 0.0f;
        startQuality = 1; endQuality = 2; doSwitch = true;
    } else {
        fail("unknown scenario " + scenario);
    }

    setParam(*processor, "yin", yin);
    setParam(*processor, "yang", yang);
    setParam(*processor, "mix", mix);
    setParam(*processor, "input", 0.0f);
    setParam(*processor, "output", 0.0f);
    setParam(*processor, "autoGain", 0.0f); // default is on; off for level comparability
    setParam(*processor, "quality", static_cast<float>(startQuality));
    setParam(*processor, "bypass", 0.0f);
    processor->setPlayConfigDetails(2, 2, options.sampleRate, blockSize);
    processor->prepareToPlay(options.sampleRate, blockSize);

    result.setSize(2, static_cast<int>(total), false, true, false);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, blockSize);
    Verdict verdict;

    // Windows around the switch: 250 ms before, 250 ms during (fade plus any
    // warm-up), 250 ms after. The gate is judged on that level trajectory.
    const auto window = static_cast<std::size_t>(options.sampleRate * 0.25);
    const auto beforeStart = switchAt > window ? switchAt - window : 0;
    double windowEnergy[3] = { 0.0, 0.0, 0.0 };
    std::size_t windowCount[3] = { 0, 0, 0 };

    for (std::size_t offset = 0; offset < total; offset += blockSamples) {
        if (doSwitch && offset >= switchAt && offset < switchAt + blockSamples)
            setParam(*processor, "quality", static_cast<float>(endQuality));

        const auto count = static_cast<int>(juce::jmin(blockSamples, total - offset));
        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < count; ++sample)
                block.setSample(channel, sample, programme[offset + static_cast<std::size_t>(sample)]);
        processor->processBlock(block, midi);
        for (int channel = 0; channel < 2; ++channel)
            result.copyFrom(channel, static_cast<int>(offset), block, channel, 0, count);

        for (int sample = 0; sample < count; ++sample) {
            const auto value = std::abs(block.getSample(0, sample));
            verdict.peak = juce::jmax(verdict.peak, static_cast<double>(value));
            const auto position = offset + static_cast<std::size_t>(sample);
            if (!doSwitch)
                continue;
            int slot = -1;
            if (position >= beforeStart && position < switchAt)
                slot = 0;
            else if (position >= switchAt && position < switchAt + window)
                slot = 1;
            else if (position >= switchAt + window && position < switchAt + 2 * window)
                slot = 2;
            if (slot >= 0) {
                windowEnergy[slot] += static_cast<double>(value) * value;
                ++windowCount[slot];
            }
        }
    }

    double energy = 0.0;
    std::size_t samples = 0;
    for (int channel = 0; channel < 2; ++channel) {
        const auto* data = result.getReadPointer(channel);
        for (std::size_t index = 0; index < total; ++index) {
            energy += static_cast<double>(data[index]) * data[index];
            ++samples;
        }
    }
    verdict.rms = std::sqrt(energy / static_cast<double>(std::max<std::size_t>(1, samples)));

    if (doSwitch) {
        const auto levelOf = [&windowEnergy, &windowCount](int slot) {
            return windowCount[slot] > 0
                ? std::sqrt(windowEnergy[slot] / static_cast<double>(windowCount[slot])) : 0.0;
        };
        verdict.windowBefore = levelOf(0);
        verdict.windowDuring = levelOf(1);
        verdict.windowAfter = levelOf(2);
    }

    // Early/late halves give the steady-state level the fade has to preserve.
    {
        const auto half = total / 2;
        double early = 0.0, late = 0.0;
        const auto* data = result.getReadPointer(0);
        for (std::size_t index = window; index < half && index < total; ++index)
            early += static_cast<double>(data[index]) * data[index];
        for (std::size_t index = half + window; index < total; ++index)
            late += static_cast<double>(data[index]) * data[index];
        const auto divisor = static_cast<double>(std::max<std::size_t>(1, half - window));
        verdict.earlyRms = std::sqrt(early / divisor);
        verdict.lateRms = std::sqrt(late / divisor);
    }
    return verdict;
}

void writeWav(const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate) {
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        fail("cannot open " + file.getFullPathName().toStdString());
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        format.createWriterFor(stream.release(), sampleRate,
                               static_cast<unsigned int>(buffer.getNumChannels()), 32, {}, 0));
    if (writer == nullptr)
        fail("cannot create WAV writer for " + file.getFullPathName().toStdString());
    writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: listengate <scenario> <output.wav>\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Options options;
    options.scenario = argv[1];
    options.output = juce::File(juce::String(argv[2]));
    if (const auto* rate = std::getenv("LISTENGATE_RATE"))
        options.sampleRate = std::atof(rate);
    if (const auto* seconds = std::getenv("LISTENGATE_SECONDS"))
        options.seconds = std::atof(seconds);

    juce::AudioBuffer<float> buffer;
    const auto verdict = render(options, options.scenario, buffer);
    options.output.getParentDirectory().createDirectory();
    writeWav(options.output, buffer, options.sampleRate);

    std::printf("scenario=%s peak=%.6f rms=%.6f early=%.6f late=%.6f",
                options.scenario.c_str(), verdict.peak, verdict.rms,
                verdict.earlyRms, verdict.lateRms);
    if (verdict.windowBefore > 0.0)
        std::printf(" winBefore=%.6f winDuring=%.6f winAfter=%.6f",
                    verdict.windowBefore, verdict.windowDuring, verdict.windowAfter);
    std::printf("\n");
    return 0;
}
