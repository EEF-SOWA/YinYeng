#pragma once

#include <JuceHeader.h>

#include <array>

class YinYengLookAndFeel;

// Formula-driven harmonic colour preview. Pure UI math and painting, not a component.
class HarmonicPreview final {
public:
    struct Params {
        double yin = 0.0;
        double yang = 0.0;
        double inputDb = 0.0;
        double mix = 1.0;
        double outputDb = 0.0;
        bool punish = false;
        bool analogFinish = false;
        bool bypassed = false;
    };

    struct Snapshot {
        std::array<float, 64> dryWave {};
        std::array<float, 64> wetWave {};
        std::array<float, 6> harmonics {}; // H2..H7 in [0, 1]
    };

    static Snapshot compute(const Params& p) noexcept;
    static void paint(juce::Graphics&, juce::Rectangle<int> bounds,
                      const YinYengLookAndFeel&, const Snapshot&, const Params&);
};
