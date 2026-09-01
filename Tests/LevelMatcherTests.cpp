#include "DSP/LevelMatcher.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void testConvergesToFairComparison() {
    yinyeng::LevelMatcher matcher;
    matcher.prepare(48000.0);
    for (int i = 0; i < 48000 * 3; ++i) {
        const float phase = static_cast<float>(i) * 0.1f;
        matcher.observe(0.2f * std::sin(phase), 0.4f * std::sin(phase));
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
        matcher.observe(dry, wet);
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
        matcher.observe(0.0f, 0.0f);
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
    matcher.observe(1.0e20f, 2.0e20f);
    matcher.processGain(true);

    for (int i = 0; i < 48000 * 3; ++i) {
        const float phase = static_cast<float>(i) * 0.1f;
        matcher.observe(0.2f * std::sin(phase), 0.4f * std::sin(phase));
        matcher.processGain(true);
    }

    require(std::isfinite(matcher.currentGain()),
            "Auto Gain remained non-finite after a large finite sample");
    require(std::abs(matcher.currentGain() - 0.5f) < 0.06f,
            "Auto Gain did not recover after a large finite sample");
}
}

int main() {
    testConvergesToFairComparison();
    testDoesNotPumpOnTransients();
    testSilenceProducesFiniteUnityGain();
    testRecoversAfterLargeFiniteSample();
    std::cout << "PASS: bounded perceived level matching\n";
    return 0;
}
