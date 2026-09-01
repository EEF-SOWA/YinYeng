#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace yinyeng {

enum class DistortionAlgorithm { softClip = 0, waveFold, bitCrush, rectify };
enum class YinAlgorithm { softSaturation = 0, cubic, sineShape, chebyshev3 };

struct Parameters {
    float inputTrimDb = 0.0f;
    float yinEffect = 0.0f;
    float yinCurve = 0.0f;
    YinAlgorithm yinAlgorithm = YinAlgorithm::softSaturation;
    float yangDrive = 0.0f;
    float yangMix = 0.0f;
    DistortionAlgorithm yangAlgorithm = DistortionAlgorithm::softClip;
    float tapeDrive = 0.0f;
    float tapeBias = 0.0f;
    float tapeMix = 0.0f;
    float outputTrimDb = 0.0f;
    float dryWet = 1.0f;
    bool multiband = false;
};

class Processor {
public:
    void prepare(double sampleRate, std::size_t maxBlockSize);
    void reset();
    void setParameters(const Parameters& parameters);
    const Parameters& getParameters() const noexcept { return parameters; }

    void processStereo(float* left, float* right, std::size_t numSamples);

private:
    struct OnePole {
        float state = 0.0f;
        float coefficient = 0.0f;
        void setCutoff(float cutoffHz, double sampleRate);
        float process(float input) noexcept;
        void reset() noexcept { state = 0.0f; }
    } lowL, lowR, highL, highR, tapeL, tapeR;

    struct DcBlocker {
        float previousInput = 0.0f;
        float previousOutput = 0.0f;
        float coefficient = 0.0f;
        void setCutoff(float cutoffHz, double sampleRate);
        float process(float input) noexcept;
        void reset() noexcept { previousInput = previousOutput = 0.0f; }
    } dcBlockL, dcBlockR;

    Parameters parameters;
    double sampleRate = 44100.0;
    float inputGain = 1.0f;
    float outputGain = 1.0f;
    float smoothedYin = 0.0f;
    float smoothedYang = 0.0f;
    float smoothedTape = 0.0f;
    float smoothedWet = 1.0f;
    std::array<OnePole, 3> tapeBandsL{};
    std::array<OnePole, 3> tapeBandsR{};
    float tapeStateL = 0.0f;
    float tapeStateR = 0.0f;
    std::array<float, 3> tapeBandStatesL{};
    std::array<float, 3> tapeBandStatesR{};

    float processSample(float input, bool leftChannel);
    float processBand(float input, float yinAmount, float yangAmount,
                      float& tapeState, OnePole& tapeFilter) const;
    float yin(float input, float amount) const noexcept;
    float yang(float input, float amount) const noexcept;
    float tape(float input, float amount, float& state, OnePole& filter) const noexcept;
    static float dbToGain(float db) noexcept;
    static float clampFinite(float value) noexcept;
};

} // namespace yinyeng
