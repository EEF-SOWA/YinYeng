#include "Palette.h"

namespace yinyeng::ui {
const YinYengPalette& defaultPalette() {
    static const YinYengPalette palette {
        .background = juce::Colour(0xff0d0f12),
        .backgroundTop = juce::Colour(0xff14171c),
        .surfaceWell = juce::Colour(0xff090b0e),
        .panel = juce::Colour(0xff14171c),
        .panelTop = juce::Colour(0xff1a1e25),
        .control = juce::Colour(0xff1c2026),
        .controlTop = juce::Colour(0xff272c35),
        .controlHover = juce::Colour(0xff2a303a),
        .hairline = juce::Colour(0x1effffff),
        .hairlineStrong = juce::Colour(0x38ffffff),
        .shadow = juce::Colour(0x88000000),
        .text = juce::Colour(0xffedf0f5),
        .textMuted = juce::Colour(0xff969ea9),
        .yin = juce::Colour(0xff58b9ff),
        .yang = juce::Colour(0xfff5ae46),
        .yinTrack = juce::Colour(0xff1d2b38),
        .yangTrack = juce::Colour(0xff382b1b),
        .alert = juce::Colour(0xffff5c48),
    };
    return palette;
}
} // namespace yinyeng::ui
