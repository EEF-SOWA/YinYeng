#include "DSP/LevelMatcher.h"
#include "support/Require.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void observeSamples(yinyeng::LevelMatcher& matcher, float dry, float wet) noexcept {
    if (!std::isfinite(dry) || !std::isfinite(wet))
        return;
    const auto drySample = static_cast<double>(dry);
    const auto wetSample = static_cast<double>(wet);
    matcher.observeEnergy(drySample * drySample, wetSample * wetSample);
}

void testConvergesToFairComparison() {
    yinyeng::LevelMatcher matcher;
    matcher.prepare(48000.0);
    for (int i = 0; i < 48000 * 3; ++i) {
        const float phase = static_cast<float>(i) * 0.1f;
        observeSamples(matcher, 0.2f * std::sin(phase), 0.4f * std::sin(phase));
        matcher.processGain(true);
    }
    require(std::abs(matcher.currentGain() - 0.5f) < 0.06f,
            "Auto Gain did not converge to a fair comparison");
    require(matcher.currentGain() >= 0.25f && matcher.currentGain() <= 4.0f,
            "Auto Gain exceeded its 12 dB correction bound");
}

void testDoesNotPumpOnTransients() {
    yinyeng::LevelMatcher matcher;
    matcher.prepare(48000.0);
    float previousGain = matcher.currentGain();
    for (int i = 0; i < 48000; ++i) {
        const bool impulse = (i % 4800) == 0;
        const float dry = impulse ? 0.9f : 0.0f;
        const float wet = impulse ? 0.9f : 0.0f;
        observeSamples(matcher, dry, wet);
        const auto gain = matcher.processGain(true);
        require(std::abs(gain - previousGain) < 0.0005f,
                "Auto Gain changed too abruptly between samples");
        previousGain = gain;
    }
}

void testSilenceProducesFiniteUnityGain() {
    yinyeng::LevelMatcher matcher;
    matcher.prepare(48000.0);
    for (int i = 0; i < 48000; ++i) {
        observeSamples(matcher, 0.0f, 0.0f);
        const auto gain = matcher.processGain(true);
        require(std::isfinite(gain), "Auto Gain produced a non-finite gain on silence");
    }
    require(std::abs(matcher.currentGain() - 1.0f) < 0.05f,
            "Auto Gain did not settle near unity on silence");
}

void testRecoversAfterLargeFiniteSample() {
    yinyeng::LevelMatcher matcher;
    matcher.prepare(48000.0);

    // These values are finite floats, but squaring them in float overflows.
    // A single hostile sample must not permanently poison the energy state.
    observeSamples(matcher, 1.0e20f, 2.0e20f);
    matcher.processGain(true);

    for (int i = 0; i < 48000 * 3; ++i) {
        const float phase = static_cast<float>(i) * 0.1f;
        observeSamples(matcher, 0.2f * std::sin(phase), 0.4f * std::sin(phase));
        matcher.processGain(true);
    }

    require(std::isfinite(matcher.currentGain()),
            "Auto Gain remained non-finite after a large finite sample");
    require(std::abs(matcher.currentGain() - 0.5f) < 0.06f,
            "Auto Gain did not recover after a large finite sample");
}

// At 8x oversampling the smoother's per-sample step rounds to nothing in float
// 0.099 dB short of its target, so Auto Gain settled differently per quality.
void testGainReachesItsTargetAtEveryRate() {
    for (const auto rate : { 48000.0, 192000.0, 384000.0 }) {
        for (const auto [dry, wet, target] : { std::array { 0.2f, 0.4f, 0.5f }, std::array { 0.4f, 0.2f, 2.0f } }) {
            yinyeng::LevelMatcher matcher;
            matcher.prepare(rate);
            for (int i = 0; i < static_cast<int>(rate * 10.0); ++i) { // 20 gain time constants
                observeSamples(matcher, dry, wet);
                matcher.processGain(true);
            }
            require(std::abs(matcher.currentGain() - target) < 1.0e-4f,
                    "Auto Gain stalled short of its target");
        }
    }
}
void testInvalidSampleRatesFallback() {
    for (const double badRate : { 0.0, -48000.0, std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity() }) {
        yinyeng::LevelMatcher matcher;
        matcher.prepare(badRate);
        for (int i = 0; i < 4800; ++i) {
            observeSamples(matcher, 0.2f, 0.4f);
            require(std::isfinite(matcher.processGain(true)), "bad sample rate produced non-finite gain");
        }
        require(matcher.currentGain() < 0.99f, "bad sample rate froze LevelMatcher gain");
    }
}
}

int main() {
    testConvergesToFairComparison();
    testDoesNotPumpOnTransients();
    testSilenceProducesFiniteUnityGain();
    testRecoversAfterLargeFiniteSample();
    testGainReachesItsTargetAtEveryRate();
    testInvalidSampleRatesFallback();
    std::cout << "PASS: bounded perceived level matching\n";
    return 0;
}
