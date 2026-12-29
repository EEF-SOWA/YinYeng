#pragma once

#include <JuceHeader.h>

#include <array>
#include <vector>

namespace yinyeng::ui {

// Every rectangle the editor places, paints or invalidates, derived once from
// the editor's local bounds. The editor only applies these to its components.
struct EditorLayout {
    struct Caption {
        enum class Role { plain, yin, yang };

        juce::String text;
        juce::Rectangle<int> area;
        float size = 11.0f;
        bool centred = true;
        Role role = Role::plain;
    };

    struct Trim {
        juce::Rectangle<int> bounds;
        int textBoxWidth = 0;
        int textBoxHeight = 0;
    };

    static EditorLayout compute(juce::Rectangle<int> localBounds);

    bool hasContent() const noexcept { return !yinMacro.isEmpty(); }
    juce::Rectangle<int> balanceRepaintArea() const;

    juce::Rectangle<int> bounds;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<int> wordmarkArea;
    juce::Rectangle<int> stageArea;
    juce::Rectangle<int> stripArea;
    juce::Rectangle<int> centreColumn;
    int stripDividerX = 0;
    int matchDividerX = 0;
    std::vector<Caption> captions;

    juce::Rectangle<int> yinMacro;
    juce::Rectangle<int> yangMacro;
    juce::Rectangle<int> link;
    juce::Rectangle<int> inputMeter;
    juce::Rectangle<int> outputMeter;
    juce::Rectangle<int> inputReadout;
    juce::Rectangle<int> outputReadout;
    juce::Rectangle<int> deltaReadout;

    juce::Rectangle<int> balanceEmblem;
    juce::Rectangle<int> balanceArea;
    juce::Rectangle<int> balanceValueArea;
    juce::Rectangle<int> balanceBar;

    juce::Rectangle<int> quality;
    juce::Rectangle<int> presetBrowser;
    juce::Rectangle<int> savePreset;
    juce::Rectangle<int> bypass;

    juce::Rectangle<int> punish;
    juce::Rectangle<int> analogFinish;
    juce::Rectangle<int> autoGain;
    juce::Rectangle<int> compensationReadout;
    juce::Rectangle<int> matchWell;
    std::array<Trim, 3> trims; // INPUT, MIX, OUTPUT
};

} // namespace yinyeng::ui
