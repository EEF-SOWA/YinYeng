#pragma once

#include "EditorLayout.h"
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
        juce::String balanceText;
    };

    EditorDrawing(juce::Graphics&, const YinYengLookAndFeel&, const EditorLayout&,
                  juce::Rectangle<int> editorBounds, State state);
    void paint();
    static juce::Font captionFontFor(const YinYengLookAndFeel&, const EditorLayout::Caption&);

private:
    void paintBackdrop();
    void paintHeader();
    void paintStrip();
    void paintStageFrame();
    void paintEmblem();
    void paintMeterScale();
    void paintCaptions();

    juce::Graphics& g;
    const YinYengLookAndFeel& lookAndFeel;
    const EditorLayout& layout;
    juce::Rectangle<int> bounds;
    State state;
};

} // namespace yinyeng::ui
