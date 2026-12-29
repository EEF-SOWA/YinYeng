#pragma once

#include <JuceHeader.h>

// One dark anodized studio palette with a single 45-degree top-left light grammar.
// Green is absent: YIN is cool sapphire-cyan, YANG warm amber-gold, and alert/punish vermilion.
struct YinYengPalette {
    juce::Colour background;
    juce::Colour backgroundTop;
    juce::Colour surfaceWell;
    juce::Colour panel;
    juce::Colour panelTop;
    juce::Colour control;
    juce::Colour controlTop;
    juce::Colour controlHover;
    juce::Colour hairline;
    juce::Colour hairlineStrong;
    juce::Colour shadow;
    juce::Colour text;
    juce::Colour textMuted;
    juce::Colour yin;
    juce::Colour yang;
    juce::Colour yinTrack;
    juce::Colour yangTrack;
    juce::Colour alert;
};

namespace yinyeng::ui {
const YinYengPalette& defaultPalette();
}
