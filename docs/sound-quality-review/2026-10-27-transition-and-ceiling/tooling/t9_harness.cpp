// T9 tier-transition harness: renders a steady tone through the real plug-in
// processor (not the DSP core), switches quality mid-stream, and writes raw
// float32 mono. Used to re-measure the tier-switch level swell.
#include <PluginProcessor.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
float getArg(int argc, char** argv, const char* name, float fallback) {
    for (int i = 1; i < argc - 1; ++i)
        if (std::strcmp(argv[i], name) == 0)
            return static_cast<float>(std::atof(argv[i + 1]));
    return fallback;
}
const char* getArgStr(int argc, char** argv, const char* name, const char* fallback) {
    for (int i = 1; i < argc - 1; ++i)
        if (std::strcmp(argv[i], name) == 0)
            return argv[i + 1];
    return fallback;
}
bool hasFlag(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], name) == 0)
            return true;
    return false;
}
} // namespace

int main(int argc, char** argv) {
    const auto output = getArgStr(argc, argv, "--output", "/tmp/t9v2/out.raw");
    const auto rate = static_cast<double>(getArg(argc, argv, "--sample-rate", 96000.0f));
    const auto frequency = static_cast<double>(getArg(argc, argv, "--frequency", 10000.0f));
    const auto amplitude = static_cast<double>(getArg(argc, argv, "--amplitude", 1.0f));
    const auto total = static_cast<int>(getArg(argc, argv, "--samples", 65536.0f));
    const auto block = static_cast<int>(getArg(argc, argv, "--block", 64.0f));
    const auto switchAt = static_cast<int>(getArg(argc, argv, "--switch", 32768.0f));
    const auto fromQ = static_cast<int>(getArg(argc, argv, "--from-quality", 0.0f));
    const auto toQ = static_cast<int>(getArg(argc, argv, "--to-quality", 0.0f));
    const auto quality = static_cast<int>(getArg(argc, argv, "--quality", 2.0f));
    const auto yin = getArg(argc, argv, "--yin", 1.0f);
    const auto yang = getArg(argc, argv, "--yang", 0.0f);
    const auto mix = getArg(argc, argv, "--mix", 1.0f);
    const bool switchQuality = hasFlag(argc, argv, "--switch-quality");

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto setParam = [&processor](const char* id, float value) {
        for (auto* p : processor->getParameters()) {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                if (ranged->paramID == id) {
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
                    return;
                }
            }
        }
    };
    setParam("yin", yin);
    setParam("yang", yang);
    setParam("mix", mix);
    setParam("autoGain", 0.0f);
    setParam("quality", static_cast<float>(switchQuality ? fromQ : quality));
    processor->setPlayConfigDetails(1, 1, rate, block);
    processor->prepareToPlay(rate, block);

    FILE* file = std::fopen(output, "wb");
    if (file == nullptr) {
        std::fprintf(stderr, "cannot open %s\n", output);
        return 1;
    }

    juce::MidiBuffer midi;
    int position = 0;
    while (position < total) {
        const auto length = std::min(block, total - position);
        if (switchQuality && position >= switchAt && position - length < switchAt)
            setParam("quality", static_cast<float>(toQ));
        juce::AudioBuffer<float> buffer(1, length);
        for (int i = 0; i < length; ++i) {
            const auto index = position + i;
            buffer.setSample(0, i, static_cast<float>(amplitude
                * std::sin(2.0 * M_PI * frequency * static_cast<double>(index) / rate)));
        }
        processor->processBlock(buffer, midi);
        std::fwrite(buffer.getReadPointer(0), sizeof(float), static_cast<std::size_t>(length), file);
        position += length;
    }
    std::fclose(file);
    processor->releaseResources();
    std::printf("%s\n", output);
    return 0;
}
