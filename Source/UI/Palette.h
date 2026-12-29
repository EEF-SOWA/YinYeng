#pragma once

#include <JuceHeader.h>

// One neutral dark palette. Green is absent: YIN is cool blue, YANG warm amber
// and ENGAGED/alert states take vermilion.
struct YinYengPalette {
    juce::Colour background;
    juce::Colour panel;
    juce::Colour control;
    juce::Colour controlHover;
    juce::Colour hairline;
    juce::Colour hairlineStrong;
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
