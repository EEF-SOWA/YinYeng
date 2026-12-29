#pragma once

#include <JuceHeader.h>

#include <array>
#include <vector>

namespace yinyeng::ui {

// Every rectangle the editor places, paints or invalidates, derived once from
// the editor's local bounds. The editor only applies these to its components.
struct EditorLayout {
    struct Caption {
        enum class Role { plain, yin, yinHarmonics, yang, yangHarmonics };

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
    juce::Rectangle<int> emblemRepaintArea() const;
    float gwaeHalf() const;
    std::array<juce::Point<float>, 4> gwaeCorners() const;
    juce::Rectangle<float> taijiField() const;

    juce::Rectangle<int> bounds;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<int> stageArea;
    juce::Rectangle<int> stripArea;
    juce::Rectangle<int> centreColumn;
    std::array<juce::Rectangle<int>, 2> stripModules;
    juce::Rectangle<int> balanceArea;
    juce::Rectangle<int> balanceValueArea;
    juce::Rectangle<float> emblemArea;
    std::vector<Caption> captions;

    juce::Rectangle<int> yinMacro;
    juce::Rectangle<int> yangMacro;
    juce::Rectangle<int> link;
    juce::Rectangle<int> inputMeter;
    juce::Rectangle<int> outputMeter;
    juce::Rectangle<int> inputReadout;
    juce::Rectangle<int> outputReadout;
    juce::Rectangle<int> deltaReadout;

    juce::Rectangle<int> quality;
    juce::Rectangle<int> presetBrowser;
    juce::Rectangle<int> savePreset;
    juce::Rectangle<int> skinSelector;

    juce::Rectangle<int> punish;
    juce::Rectangle<int> analogFinish;
    juce::Rectangle<int> autoGain;
    juce::Rectangle<int> bypass;
    juce::Rectangle<int> compensationReadout;
    std::array<Trim, 3> trims; // INPUT, MIX, OUTPUT
};

} // namespace yinyeng::ui
