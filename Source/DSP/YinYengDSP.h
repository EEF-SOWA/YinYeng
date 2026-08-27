#pragma once

#include "DSP/HarmonicEngine.h"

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

    void processStereo(float* left, float* right, std::size_t numSamples);

private:
    float processSample(float input, int channel) noexcept;
    static float dbToGain(float db) noexcept;

    Parameters parameters;
    std::array<HarmonicEngine, 2> harmonicEngines;
};

} // namespace yinyeng
