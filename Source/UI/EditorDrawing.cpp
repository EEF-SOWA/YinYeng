#include "EditorDrawing.h"
#include "Meter.h"
#include "Tokens.h"

#include <cmath>

namespace yinyeng::ui {

using namespace tokens;

EditorDrawing::EditorDrawing(juce::Graphics& graphics, const YinYengLookAndFeel& lf,
                             const EditorLayout& editorLayout, State editorState)
    : g(graphics), lookAndFeel(lf), layout(editorLayout), state(editorState) {}

void EditorDrawing::paint() {
    paintBackdrop();
    paintHeader();
    paintChrome();
    if (layout.hasContent()) {
        paintBalance();
        paintMeterScale();
    }
    paintCaptions();
}

void EditorDrawing::paintBackdrop() {
    g.fillAll(lookAndFeel.getPalette().background);
}

void EditorDrawing::paintHeader() {
    const auto& palette = lookAndFeel.getPalette();
    const auto rowCentreY = static_cast<float>(layout.headerArea.getY() + captionHeight + space4 + controlHeight / 2);
    const auto markSize = 20.0f;
    const auto markCentre = juce::Point<float>(layout.headerArea.getX() + markSize * 0.5f, rowCentreY);
    const auto mark = juce::Rectangle<float>(markSize, markSize).withCentre(markCentre);

    // Minimal split disc: the only brand mark the editor carries.
    const auto radius = markSize * 0.5f;
    g.setColour(palette.text);
    g.fillEllipse(mark);
    juce::Path darkHalf;
    darkHalf.addCentredArc(markCentre.x, markCentre.y, radius, radius, 0.0f,
                           -juce::MathConstants<float>::halfPi,
                           juce::MathConstants<float>::halfPi, true);
    darkHalf.closeSubPath();
    g.setColour(palette.background);
    g.fillPath(darkHalf);
    const auto dotSize = radius * 0.44f;
    g.setColour(palette.background);
    g.fillEllipse(juce::Rectangle<float>(dotSize, dotSize).withCentre({ markCentre.x - radius * 0.5f, markCentre.y }));
    g.setColour(palette.text);
    g.fillEllipse(juce::Rectangle<float>(dotSize, dotSize).withCentre({ markCentre.x + radius * 0.5f, markCentre.y }));

    g.setColour(palette.text);
    g.setFont(lookAndFeel.wordmarkFont(textWordmark));
    const auto wordmark = layout.wordmarkArea.withTrimmedLeft(static_cast<int>(markSize) + space12)
                              .withY(static_cast<int>(rowCentreY) - 20).withHeight(40);
    g.drawFittedText("YIN & YENG", wordmark, juce::Justification::centredLeft, 1);
}

void EditorDrawing::paintChrome() {
    const auto& palette = lookAndFeel.getPalette();
    // A hairline separates the header from the stage.
    const auto ruleY = static_cast<float>(layout.headerArea.getBottom() + space8);
    g.setColour(palette.hairline);
    g.fillRect(static_cast<float>(layout.headerArea.getX()), ruleY,
               static_cast<float>(layout.headerArea.getWidth()), 1.0f);

    // Bottom strip panel and the divider between trims and effect toggles.
    const auto strip = layout.stripArea.toFloat();
    g.setColour(palette.panel);
    g.fillRoundedRectangle(strip, radiusMedium);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(strip.reduced(0.5f), radiusMedium, 1.0f);
    g.fillRect(static_cast<float>(layout.stripDividerX), strip.getY() + 12.0f, 1.0f, strip.getHeight() - 24.0f);
}

void EditorDrawing::paintBalance() {
    const auto& palette = lookAndFeel.getPalette();
    const auto bar = layout.balanceBar.toFloat();
    const auto corner = bar.getHeight() * 0.5f;

    g.setColour(palette.yinTrack);
    g.fillRoundedRectangle(bar, corner);
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(juce::Rectangle<int>(static_cast<int>(bar.getCentreX()),
                                                static_cast<int>(bar.getY()),
                                                static_cast<int>(bar.getWidth() * 0.5f + 1.0f),
                                                static_cast<int>(bar.getHeight())));
        g.setColour(palette.yangTrack);
        g.fillRoundedRectangle(bar, corner);
    }

    const auto balance = static_cast<float>(state.yang - state.yin);
    const auto lean = balance < 0.0f ? palette.yin : palette.yang;
    const auto halfWidth = bar.getWidth() * 0.5f;
    if (!state.bypassed && std::abs(balance) > 0.005f) {
        const auto span = juce::jlimit(0.0f, halfWidth, std::abs(balance) * halfWidth);
        const auto fill = balance < 0.0f
            ? juce::Rectangle<float>(bar.getCentreX() - span, bar.getY(), span, bar.getHeight())
            : juce::Rectangle<float>(bar.getCentreX(), bar.getY(), span, bar.getHeight());
        g.setColour(lean);
        g.fillRoundedRectangle(fill, corner);
    }

    // Centre mark and a small indicator on the active side.
    g.setColour(palette.textMuted.withAlpha(0.7f));
    g.fillRect(bar.getCentreX() - 0.5f, bar.getY() - 3.0f, 1.0f, bar.getHeight() + 6.0f);

    g.setColour(state.bypassed || std::abs(balance) < 0.005f ? palette.text : lean);
    g.setFont(lookAndFeel.captionFont(textValue, true));
    g.drawFittedText(state.balanceText, layout.balanceValueArea, juce::Justification::centred, 1);
}

void EditorDrawing::paintMeterScale() {
    const auto& palette = lookAndFeel.getPalette();
    // Each meter carries its dB scale on the outer side only, on its own mapping.
    g.setColour(palette.textMuted);
    g.setFont(lookAndFeel.captionFont(textCaption, false));
    for (const auto db : { 0, -12, -24, -36, -48, -60 }) {
        const auto y = static_cast<float>(layout.inputMeter.getY())
                     + YinYengMeter::yForDb(static_cast<float>(db), layout.inputMeter.getHeight());
        const auto row = juce::Rectangle<float>(0.0f, y - 7.0f, 28.0f, 14.0f);
        g.drawText(juce::String(db), row.withRightX(static_cast<float>(layout.inputMeter.getX()) - 3.0f),
                   juce::Justification::centredRight, false);
        g.drawText(juce::String(db), row.withX(static_cast<float>(layout.outputMeter.getRight()) + 3.0f),
                   juce::Justification::centredLeft, false);
    }
}

void EditorDrawing::paintCaptions() {
    const auto& palette = lookAndFeel.getPalette();
    for (const auto& caption : layout.captions) {
        auto colour = palette.textMuted;
        if (caption.role == EditorLayout::Caption::Role::yin)
            colour = palette.yin;
        else if (caption.role == EditorLayout::Caption::Role::yang)
            colour = palette.yang;
        g.setColour(colour);
        g.setFont(lookAndFeel.captionFont(caption.size, true));
        g.drawFittedText(caption.text, caption.area,
                         caption.centred ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

} // namespace yinyeng::ui
