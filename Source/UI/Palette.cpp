#include "Palette.h"

namespace yinyeng::ui {
const YinYengPalette& defaultPalette() {
    static const YinYengPalette palette {
        .background = juce::Colour(0xff101113),
        .panel = juce::Colour(0xff17191c),
        .control = juce::Colour(0xff1e2125),
        .controlHover = juce::Colour(0xff272b30),
        .hairline = juce::Colour(0x1fffffff),
        .hairlineStrong = juce::Colour(0x3dffffff),
        .text = juce::Colour(0xffe8eaed),
        .textMuted = juce::Colour(0xff939aa4),
        .yin = juce::Colour(0xff5cb8ff),
        .yang = juce::Colour(0xfff5b14c),
        .yinTrack = juce::Colour(0xff23303c),
        .yangTrack = juce::Colour(0xff3b2f1e),
        .alert = juce::Colour(0xffff5a46),
    };
    return palette;
}
} // namespace yinyeng::ui
