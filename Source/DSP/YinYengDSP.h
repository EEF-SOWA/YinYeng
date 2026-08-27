#pragma once

#include "DSP/HarmonicEngine.h"
#include "DSP/LevelMatcher.h"

#include <array>
#include <cstddef>

namespace yinyeng {

struct Parameters {
    float yin = 0.0f;
    float yang = 0.0f;
    float inputDb = 0.0f;
    float mix = 1.0f;
    float outputDb = 0.0f;
    bool autoGain = true;
    bool bypass = false;
};

class Processor {
public:
    void prepare(double sampleRate, std::size_t maxBlockSize);
    void reset();
    void setParameters(const Parameters& parameters);
    const Parameters& getParameters() const noexcept { return parameters; }
    double getSampleRate() const noexcept { return sampleRate; }
    float getAutoGainCompensationDb() const noexcept { return levelMatcher.compensationDb(); }

    void processStereo(float* left, float* right, std::size_t numSamples);

private:
    struct ShapedSample {
        float dry = 0.0f;
        float wet = 0.0f;
    };

    ShapedSample shapeChannel(float input, int channel) noexcept;
    static float dbToGain(float db) noexcept;

    struct ShapingState {
        float lowpass = 0.0f;
        float fastEnvelope = 0.0f;
        float slowEnvelope = 0.0f;
    };

    Parameters parameters;
    std::array<HarmonicEngine, 2> harmonicEngines;
    std::array<ShapingState, 2> shapingStates;
    LevelMatcher levelMatcher;
    double sampleRate = 48000.0;
};

} // namespace yinyeng
