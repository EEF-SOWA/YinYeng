#include "Palette.h"

namespace yinyeng::ui {
const YinYengPalette& defaultPalette() {
    static const YinYengPalette palette {
        .background = juce::Colour(0xff101211),
        .backgroundTop = juce::Colour(0xff151817),
        .surfaceWell = juce::Colour(0xff0a0c0b),
        .panel = juce::Colour(0xff151817),
        .panelTop = juce::Colour(0xff1b1f1d),
        .control = juce::Colour(0xff1c201e),
        .controlTop = juce::Colour(0xff252a27),
        .controlHover = juce::Colour(0xff2b312d),
        .hairline = juce::Colour(0x1eefe6d6),
        .hairlineStrong = juce::Colour(0x38efe6d6),
        .giltRule = juce::Colour(0x48bfa575),
        .shadow = juce::Colour(0x8c000000),
        .text = juce::Colour(0xffece6da),
        .textMuted = juce::Colour(0xffb1aa9b),
        .yin = juce::Colour(0xff6fc4b0),
        .yang = juce::Colour(0xffddb26b),
        .yinTrack = juce::Colour(0xff1b2c28),
        .yangTrack = juce::Colour(0xff33291b),
        .meterFill = juce::Colour(0xffc9c3b5),
        .meterTrack = juce::Colour(0xff222624),
        .activeNeutral = juce::Colour(0xffe2d6be),
        .alert = juce::Colour(0xffe35d47),
        .sumiCapTop = juce::Colour(0xff262b29),
        .sumiCapBottom = juce::Colour(0xff151817),
        .porcelainCapTop = juce::Colour(0xffebe4d5),
        .porcelainCapBottom = juce::Colour(0xffcfc5b2),
        .porcelainPointer = juce::Colour(0xff1c1915),
    };
    return palette;
}
} // namespace yinyeng::ui
