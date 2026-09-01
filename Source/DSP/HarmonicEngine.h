#pragma once

#include <array>

namespace yinyeng {

// HarmonicEngine generates program-dependent odd (YIN) and even (YANG)
// harmonic content from a bounded polynomial residual model. It is allocation
// free and branch free per sample so it is safe to call from an audio
// callback.
class HarmonicEngine {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // macros are expected to already be normalized to [0, 1].
    void setMacros(float yin, float yang) noexcept;

    // channel index selects independent envelope/DC state per channel
    // (0 = left, 1 = right).
    float process(float input, int channel) noexcept;

private:
    struct ChannelState {
        float dcOdd = 0.0f;
        float dcEven = 0.0f;
        float envelope = 0.0f;
    };

    std::array<ChannelState, 2> channels{};
    double sampleRate = 48000.0;
    float yinMacro = 0.0f;
    float yangMacro = 0.0f;
    float dcBlockCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
};

} // namespace yinyeng
