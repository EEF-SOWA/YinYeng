#pragma once

#include "Tokens.h"

#include <JuceHeader.h>

#include <array>
#include <vector>

namespace yinyeng::ui {

// Every rectangle the editor places, paints or invalidates, derived once from
// the editor's local bounds. The editor only applies these to its components.
struct EditorLayout {
    const tokens::Metrics* metrics = &tokens::small;

    struct Caption {
        juce::String text;
        juce::Rectangle<int> area;
        float size = tokens::small.caption;
        bool centred = true;
    };

    static EditorLayout compute(juce::Rectangle<int> localBounds);

    bool hasContent() const noexcept { return !yinMacro.isEmpty(); }
    juce::Rectangle<int> balanceRepaintArea() const;

    juce::Rectangle<int> bounds;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<int> wordmarkArea;
    juce::Rectangle<int> sealArea;
    int headerRuleY = 0;
    juce::Rectangle<int> stageArea;
    juce::Rectangle<int> stripArea;
    juce::Rectangle<int> centreColumn;
    int stripDividerX = 0;
    int matchDividerX = 0;
    std::vector<Caption> captions;

    juce::Rectangle<int> yinMacro;
    juce::Rectangle<int> yangMacro;
    juce::Rectangle<int> yinTitleArea;
    juce::Rectangle<int> yangTitleArea;
    juce::Rectangle<int> yinFootArea;
    juce::Rectangle<int> yangFootArea;
    juce::Rectangle<int> previewWell;
    juce::Rectangle<int> balanceRow;
    juce::Rectangle<int> balanceEmblem;
    juce::Rectangle<int> balanceValueArea;
    juce::Rectangle<int> link;
    juce::Rectangle<int> previewDivider;   // horizontal gilt rule with centred diamond
    juce::Rectangle<int> meterCaptionRow;
    juce::Rectangle<int> inputMeter;
    juce::Rectangle<int> outputMeter;
    juce::Rectangle<int> meterScale;       // shared dB scale column between the meters
    juce::Rectangle<int> inputReadout;
    juce::Rectangle<int> outputReadout;
    juce::Rectangle<int> deltaReadout;

    juce::Rectangle<int> quality;
    juce::Rectangle<int> presetPrev;
    juce::Rectangle<int> presetBrowser;
    juce::Rectangle<int> presetNext;
    juce::Rectangle<int> savePreset;
    juce::Rectangle<int> undoButton;
    juce::Rectangle<int> redoButton;
    juce::Rectangle<int> abToggle;
    juce::Rectangle<int> abCopy;
    juce::Rectangle<int> bypass;

    juce::Rectangle<int> punish;
    juce::Rectangle<int> analogFinish;
    juce::Rectangle<int> autoGain;
    juce::Rectangle<int> compensationReadout;
    juce::Rectangle<int> outputCaptionArea;
    std::array<juce::Rectangle<int>, 3> trims; // INPUT, MIX, OUTPUT
};

} // namespace yinyeng::ui
