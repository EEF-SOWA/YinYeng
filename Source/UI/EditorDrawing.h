#pragma once

#include "EditorLayout.h"
#include "HarmonicPreview.h"
#include "LookAndFeel.h"

namespace yinyeng::ui {

// Paints everything the editor owns below its child components, from the
// shared EditorLayout and the values the editor reads from its controls.
class EditorDrawing final {
public:
    struct State {
        double yin = 0.0;
        double yang = 0.0; // audible YANG: follows YIN while linked
        bool bypassed = false;
        bool punish = false;
        bool analogFinish = false;
        double inputDb = 0.0;
        double mix = 1.0;
        double outputDb = 0.0;
        HarmonicPreview::Snapshot preview;
        juce::String balanceText;
    };

    EditorDrawing(juce::Graphics&, const YinYengLookAndFeel&, const EditorLayout&, State state);
    void paint();

private:
    void paintBackdrop();
    void paintHeader();
    void paintMacroTitles();
    void paintStageChrome();
    void paintStrip();
    void paintBalance();
    void paintHarmonicPreview();
    void paintMeterScale();
    void paintCaptions();

    juce::Graphics& g;
    const YinYengLookAndFeel& lookAndFeel;
    const EditorLayout& layout;
    State state;
    juce::Rectangle<int> clip;
};

} // namespace yinyeng::ui
