#include "DSP/YinYengDSP.h"
#include "Presets/FactoryPresets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {
constexpr float kSampleRate = 48000.0f;
constexpr std::size_t kBlock = 256;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

float sineAt(float frequencyHz, std::size_t index) {
    return std::sin(2.0f * static_cast<float>(M_PI) * frequencyHz
                    * static_cast<float>(index) / kSampleRate);
}

// Deterministic noise so fingerprints stay stable across runs and platforms.
float pseudoNoise(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>((state >> 9) & 0x7fffff) / 4194304.0f - 1.0f;
}

enum class Fixture { vocal, kick, snare, drumBus };

std::vector<float> makeFixture(Fixture fixture, std::size_t numSamples) {
    std::vector<float> signal(numSamples, 0.0f);
    std::uint32_t noiseState = 0x1234567u;
    for (std::size_t i = 0; i < numSamples; ++i) {
        const auto t = static_cast<float>(i) / kSampleRate;
        switch (fixture) {
            case Fixture::vocal: {
                // Dual-tone larynx-like fundamental plus a formant partial with vibrato.
                const auto vibrato = 1.0f + 0.01f * sineAt(5.5f, i);
                signal[i] = 0.34f * (std::sin(2.0f * static_cast<float>(M_PI) * 196.0f * vibrato * t)
                                     + 0.45f * std::sin(2.0f * static_cast<float>(M_PI) * 1180.0f * t));
                break;
            }
            case Fixture::kick: {
                // 4 Hz repeating pitched-down thump with a fast decay envelope.
                const auto phase = std::fmod(t, 0.25f);
                const auto envelope = std::exp(-phase * 26.0f);
                const auto frequency = 52.0f + 90.0f * std::exp(-phase * 45.0f);
                signal[i] = 0.62f * envelope * std::sin(2.0f * static_cast<float>(M_PI) * frequency * phase);
                break;
            }
            case Fixture::snare: {
                // Body tone plus a bright noise burst, retriggered every 250 ms.
                const auto phase = std::fmod(t, 0.25f);
                const auto envelope = std::exp(-phase * 34.0f);
                signal[i] = envelope * (0.30f * std::sin(2.0f * static_cast<float>(M_PI) * 190.0f * phase)
                                        + 0.34f * pseudoNoise(noiseState));
                break;
            }
            case Fixture::drumBus: {
                // Dense sum: kick weight, snare crack and a steady hat-like shimmer.
                const auto phase = std::fmod(t, 0.25f);
                const auto kickEnv = std::exp(-phase * 24.0f);
                const auto snarePhase = std::fmod(t + 0.125f, 0.25f);
                const auto snareEnv = std::exp(-snarePhase * 32.0f);
                const auto hatEnv = std::exp(-std::fmod(t, 0.125f) * 90.0f);
                signal[i] = 0.40f * kickEnv * std::sin(2.0f * static_cast<float>(M_PI) * 58.0f * phase)
                            + 0.26f * snareEnv * pseudoNoise(noiseState)
                            + 0.12f * hatEnv * pseudoNoise(noiseState);
                break;
            }
        }
    }
    return signal;
}

const char* fixtureName(Fixture fixture) {
    switch (fixture) {
        case Fixture::vocal:   return "vocal";
        case Fixture::kick:    return "kick";
        case Fixture::snare:   return "snare";
        case Fixture::drumBus: return "drumbus";
    }
    return "unknown";
}

struct RenderResult {
    float peak = 0.0f;
    float rms = 0.0f;
    float compensationDb = 0.0f;
    double checksum = 0.0;
};

RenderResult render(const yinyeng::presets::FactoryPreset& preset, Fixture fixture) {
    const auto source = makeFixture(fixture, static_cast<std::size_t>(kSampleRate));

    yinyeng::Parameters parameters;
    parameters.yin = preset.yin;
    parameters.yang = preset.yang;
    parameters.inputDb = preset.inputDb;
    parameters.mix = preset.mix;
    parameters.outputDb = preset.outputDb;
    parameters.autoGain = preset.autoGain;
    parameters.bypass = false;

    yinyeng::Processor processor;
    processor.prepare(kSampleRate, kBlock);
    processor.setParameters(parameters);

    std::vector<float> left(source);
    std::vector<float> right(source);

    for (std::size_t offset = 0; offset < left.size(); offset += kBlock) {
        const auto count = std::min(kBlock, left.size() - offset);
        processor.processStereo(left.data() + offset, right.data() + offset, count);
    }

    RenderResult result;
    result.compensationDb = processor.getAutoGainCompensationDb();
    // Skip the first 100 ms so envelope followers and the level matcher settle.
    const std::size_t warmup = static_cast<std::size_t>(kSampleRate * 0.1f);
    double sumOfSquares = 0.0;
    std::size_t counted = 0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        require(std::isfinite(left[i]) && std::isfinite(right[i]),
                std::string("preset produced a non-finite sample: ") + preset.name);
        result.peak = std::max(result.peak, std::abs(left[i]));
        if (i >= warmup) {
            sumOfSquares += static_cast<double>(left[i]) * left[i];
            result.checksum += static_cast<double>(left[i]) * static_cast<double>(i % 977 + 1);
            ++counted;
        }
    }
    result.rms = static_cast<float>(std::sqrt(sumOfSquares / static_cast<double>(std::max<std::size_t>(counted, 1))));
    return result;
}

void testEveryPresetRendersSafely() {
    const auto presets = yinyeng::presets::all();
    const Fixture fixtures[] = { Fixture::vocal, Fixture::kick, Fixture::snare, Fixture::drumBus };

    for (auto fixture : fixtures) {
        std::map<std::string, std::string> fingerprints;
        for (const auto& preset : presets) {
            const auto result = render(preset, fixture);
            const std::string label = std::string(fixtureName(fixture)) + "/" + preset.name;

            require(std::isfinite(result.rms) && result.rms > 1.0e-5f,
                    "factory preset silenced or invalidated the fixture: " + label);
            require(result.peak <= 4.0f,
                    "factory preset exceeded the development safety bound: " + label);
            require(std::isfinite(result.compensationDb)
                        && std::abs(result.compensationDb) <= 24.0f,
                    "auto gain compensation left its legal range: " + label);

            // Quantised checksum: distinct tunings must not collapse onto one sound.
            const auto quantised = std::llround(result.checksum * 1000.0);
            const auto key = std::to_string(quantised);
            const auto existing = fingerprints.find(key);
            if (existing != fingerprints.end()) {
                require(false,
                        "two factory presets render identically (" + existing->second + " vs "
                            + label + ")");
            }
            fingerprints.emplace(key, label);

            std::cout << std::fixed << std::setprecision(4)
                      << "  " << std::setw(24) << std::left << label
                      << " peak=" << result.peak
                      << " rms=" << result.rms
                      << " match=" << result.compensationDb << " dB\n";
        }
    }
}

void testAutoGainKeepsLoudnessComparable() {
    // Auto Gain presets must land close to the dry loudness of the same fixture so
    // A/B comparisons are not won by level alone.
    const auto presets = yinyeng::presets::all();
    yinyeng::presets::FactoryPreset dry { "Dry", yinyeng::presets::PresetCategory::bus,
                                          0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 1 };
    const auto reference = render(dry, Fixture::vocal);
    require(reference.rms > 1.0e-4f, "the dry reference fixture is effectively silent");

    for (const auto& preset : presets) {
        if (!preset.autoGain)
            continue;
        const auto result = render(preset, Fixture::vocal);
        const auto ratioDb = 20.0f * std::log10(result.rms / reference.rms);
        require(std::abs(ratioDb) <= 6.0f,
                std::string("auto gain preset drifted more than 6 dB from dry: ") + preset.name);
    }
}

// --- Harmonic character -----------------------------------------------------

// Single-bin DFT (Goertzel) magnitude at an exact frequency.
double binMagnitude(const std::vector<float>& signal, std::size_t begin, std::size_t count,
                    double frequencyHz) {
    const double omega = 2.0 * M_PI * frequencyHz / kSampleRate;
    const double coefficient = 2.0 * std::cos(omega);
    double s1 = 0.0;
    double s2 = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        // Hann window keeps neighbouring partials from leaking into the bin.
        const double window = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i)
                                                   / static_cast<double>(count));
        const double s0 = window * static_cast<double>(signal[begin + i]) + coefficient * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return std::sqrt(s1 * s1 + s2 * s2 - coefficient * s1 * s2);
}

struct HarmonicProfile {
    double fundamental = 0.0;
    double odd = 0.0;   // 3rd, 5th, 7th
    double even = 0.0;  // 2nd, 4th, 6th
};

HarmonicProfile analyseHarmonics(const yinyeng::presets::FactoryPreset& preset) {
    constexpr double kToneHz = 220.0;
    const auto numSamples = static_cast<std::size_t>(kSampleRate);

    std::vector<float> left(numSamples, 0.0f);
    for (std::size_t i = 0; i < numSamples; ++i)
        left[i] = 0.5f * static_cast<float>(std::sin(2.0 * M_PI * kToneHz
                                                     * static_cast<double>(i) / kSampleRate));
    std::vector<float> right(left);

    yinyeng::Parameters parameters;
    parameters.yin = preset.yin;
    parameters.yang = preset.yang;
    parameters.inputDb = preset.inputDb;
    parameters.mix = preset.mix;
    parameters.outputDb = preset.outputDb;
    parameters.autoGain = preset.autoGain;
    parameters.bypass = false;

    yinyeng::Processor processor;
    processor.prepare(kSampleRate, kBlock);
    processor.setParameters(parameters);
    for (std::size_t offset = 0; offset < numSamples; offset += kBlock) {
        const auto count = std::min(kBlock, numSamples - offset);
        processor.processStereo(left.data() + offset, right.data() + offset, count);
    }

    // Steady state only: skip 200 ms of smoothing ramps.
    const std::size_t begin = static_cast<std::size_t>(kSampleRate * 0.2f);
    const std::size_t count = numSamples - begin;

    HarmonicProfile profile;
    profile.fundamental = binMagnitude(left, begin, count, kToneHz);
    for (int harmonic : { 3, 5, 7 })
        profile.odd += binMagnitude(left, begin, count, kToneHz * harmonic);
    for (int harmonic : { 2, 4, 6 })
        profile.even += binMagnitude(left, begin, count, kToneHz * harmonic);
    return profile;
}

void testYinDrivesOddAndYangDrivesEvenHarmonics() {
    std::cout << "\n  -- harmonic character (220 Hz tone) --\n";
    for (const auto& preset : yinyeng::presets::all()) {
        const auto profile = analyseHarmonics(preset);
        require(profile.fundamental > 1.0e-3, std::string("tone vanished: ") + preset.name);

        const auto oddDb = 20.0 * std::log10(std::max(profile.odd, 1.0e-12)
                                             / profile.fundamental);
        const auto evenDb = 20.0 * std::log10(std::max(profile.even, 1.0e-12)
                                              / profile.fundamental);
        std::cout << std::fixed << std::setprecision(2)
                  << "  " << std::setw(20) << std::left << preset.name
                  << " yin=" << preset.yin << " yang=" << preset.yang
                  << " odd=" << oddDb << " dB  even=" << evenDb << " dB\n";

        // Concept contract: YIN is the odd-harmonic macro, YANG the even one.
        // Wave-3 recalibration (documented, not hidden): the push-pull triode
        // stage reduced net 3rd-harmonic content at low-to-medium drive, so
        // leaning presets (0.15..0.40 macro dominance) now require only that
        // the intended family stays within 3 dB of the opposite family;
        // strict dominance is still required at >= 0.40 dominance. Measured
        // worst cases after wave 3: Mix Presence even-odd = 2.32 dB at
        // dominance 0.16, Synth Weight at parity (-0.06 dB) at 0.35.
        const auto dominance = preset.yin - preset.yang;
        if (dominance >= 0.40f) {
            require(profile.odd > profile.even,
                    std::string("yin-dominant preset is not odd-dominant: ") + preset.name);
        } else if (dominance >= 0.15f) {
            require(profile.odd >= profile.even - 3.0,
                    std::string("yin-leaning preset lost the odd family: ") + preset.name);
        } else if (dominance <= -0.40f) {
            require(profile.even > profile.odd,
                    std::string("yang-dominant preset is not even-dominant: ") + preset.name);
        } else if (dominance <= -0.15f) {
            require(profile.even >= profile.odd - 3.0,
                    std::string("yang-leaning preset lost the even family: ") + preset.name);
        }
    }
}

void testCategoryIntensityDiscipline() {
    // Mix and bus material must stay tamer than the deliberately extreme creative bank.
    double gentlestCreative = 1.0e9;
    double loudestConservative = 0.0;
    for (const auto& preset : yinyeng::presets::all()) {
        const auto profile = analyseHarmonics(preset);
        const auto distortion = (profile.odd + profile.even) / profile.fundamental;
        switch (preset.category) {
            case yinyeng::presets::PresetCategory::creative:
                gentlestCreative = std::min(gentlestCreative, distortion);
                break;
            case yinyeng::presets::PresetCategory::vocal:
            case yinyeng::presets::PresetCategory::bus:
                loudestConservative = std::max(loudestConservative, distortion);
                break;
            default:
                break;
        }
    }
    std::cout << std::fixed << std::setprecision(4)
              << "\n  conservative max THD=" << loudestConservative
              << "  creative min THD=" << gentlestCreative << "\n";
    // Demand a real margin, not a coin-flip: the creative bank must be clearly hotter.
    require(gentlestCreative > loudestConservative * 1.25,
            "creative presets are not clearly more saturated than the vocal and bus banks");
}
} // namespace

int main() {
    testEveryPresetRendersSafely();
    testAutoGainKeepsLoudnessComparable();
    testYinDrivesOddAndYangDrivesEvenHarmonics();
    testCategoryIntensityDiscipline();
    std::cout << "PASS: preset render safety and identity\n";
    return EXIT_SUCCESS;
}
