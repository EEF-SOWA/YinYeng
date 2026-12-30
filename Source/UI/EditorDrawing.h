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
        const HarmonicPreview::Params& params;
        const HarmonicPreview::Snapshot& preview;
        juce::String balanceText;
    };

    EditorDrawing(juce::Graphics&, const YinYengLookAndFeel&, const EditorLayout&, const State& state);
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
    const State& state;
    juce::Rectangle<int> clip;
};

} // namespace yinyeng::ui
