#pragma once

#include <JuceHeader.h>

// One warm sumi-ink mastering palette with a single 45-degree top-left light grammar.
// YIN is restrained celadon, YANG warm gilt, vermilion is reserved for PUNISH, clip and the seal.
// shortcut: textMuted, yin and yang values below are the plan's measured tokens and their labels here are not re-derived in code.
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
    juce::Colour giltRule;
    juce::Colour shadow;
    juce::Colour text;
    juce::Colour textMuted;
    juce::Colour yin;
    juce::Colour yang;
    juce::Colour yinTrack;
    juce::Colour yangTrack;
    juce::Colour meterFill;
    juce::Colour meterTrack;
    juce::Colour activeNeutral;
    juce::Colour alert;
    juce::Colour sumiCapTop;
    juce::Colour sumiCapBottom;
    juce::Colour porcelainCapTop;
    juce::Colour porcelainCapBottom;
    juce::Colour porcelainPointer;
};

namespace yinyeng::ui {
const YinYengPalette& defaultPalette();
}
