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

namespace {
// Geometrically exact S-curve Yin-Yang half-disc path (the right/light lobe), rotated by `rotation`.
juce::Path taijiLightHalf(juce::Point<float> centre, float radius, float rotation) {
    constexpr float pi = juce::MathConstants<float>::pi;
    const auto half = radius * 0.5f;
    juce::Path p;
    p.addCentredArc(0.0f, 0.0f, radius, radius, 0.0f, 0.0f, pi, true);
    p.addCentredArc(0.0f, half, half, half, 0.0f, pi, 2.0f * pi, false);
    p.addCentredArc(0.0f, -half, half, half, 0.0f, pi, 0.0f, false);
    p.closeSubPath();
    p.applyTransform(juce::AffineTransform::rotation(rotation).translated(centre.x, centre.y));
    return p;
}
} // namespace

void EditorDrawing::paintBackdrop() {
    const auto& palette = lookAndFeel.getPalette();
    const auto b = layout.bounds.toFloat();
    // Single 45-degree top-left studio faceplate illumination over obsidian anodized graphite.
    g.setGradientFill(juce::ColourGradient(palette.backgroundTop, b.getTopLeft(),
                                           palette.background, b.getBottomRight(), false));
    g.fillRect(b);
}

void EditorDrawing::paintHeader() {
    const auto& palette = lookAndFeel.getPalette();
    const auto rowCentreY = static_cast<float>(layout.headerArea.getY() + captionHeight + space4 + controlHeight / 2);
    const auto markSize = 22.0f;
    const auto radius = markSize * 0.5f;
    const auto markCentre = juce::Point<float>(layout.headerArea.getX() + radius, rowCentreY);
    const auto mark = juce::Rectangle<float>(markSize, markSize).withCentre(markCentre);

    // Crisp geometric Yin-Yang mark in monochrome porcelain and obsidian.
    g.setColour(palette.surfaceWell);
    g.fillEllipse(mark);
    g.setColour(palette.text);
    g.fillPath(taijiLightHalf(markCentre, radius - 0.5f, 0.0f));
    const auto eyeSize = radius * 0.34f;
    g.setColour(palette.text);
    g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre({ markCentre.x, markCentre.y - radius * 0.5f }));
    g.setColour(palette.surfaceWell);
    g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre({ markCentre.x, markCentre.y + radius * 0.5f }));
    g.setColour(palette.hairlineStrong);
    g.drawEllipse(mark.reduced(0.5f), 1.0f);

    g.setColour(palette.text);
    g.setFont(lookAndFeel.wordmarkFont(textWordmark).withExtraKerningFactor(0.04f));
    const auto wordmark = layout.wordmarkArea.withTrimmedLeft(static_cast<int>(markSize) + space12)
                              .withY(static_cast<int>(rowCentreY) - 18).withHeight(36);
    g.drawFittedText("YIN & YENG", wordmark, juce::Justification::centredLeft, 1);
}

void EditorDrawing::paintChrome() {
    const auto& palette = lookAndFeel.getPalette();
    // Subtle bevelled hairline separating header from stage.
    const auto ruleY = static_cast<float>(layout.headerArea.getBottom() + space8);
    g.setColour(palette.shadow.withAlpha(0.75f));
    g.fillRect(static_cast<float>(layout.headerArea.getX()), ruleY,
               static_cast<float>(layout.headerArea.getWidth()), 1.0f);
    g.setColour(palette.hairline);
    g.fillRect(static_cast<float>(layout.headerArea.getX()), ruleY + 1.0f,
               static_cast<float>(layout.headerArea.getWidth()), 1.0f);

    // Elevated dark-anodized bottom console strip with top catchlight and two section dividers.
    const auto strip = layout.stripArea.toFloat();
    g.setGradientFill(juce::ColourGradient(palette.panelTop, strip.getTopLeft(),
                                           palette.panel, strip.getBottomLeft(), false));
    g.fillRoundedRectangle(strip, radiusMedium);
    g.setColour(juce::Colour(0x18ffffff));
    g.drawHorizontalLine(static_cast<int>(strip.getY()) + 1, strip.getX() + radiusMedium, strip.getRight() - radiusMedium);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(strip.reduced(0.5f), radiusMedium, 1.0f);
    g.fillRect(static_cast<float>(layout.stripDividerX), strip.getY() + 14.0f, 1.0f, strip.getHeight() - 28.0f);
    g.fillRect(static_cast<float>(layout.matchDividerX), strip.getY() + 14.0f, 1.0f, strip.getHeight() - 28.0f);

    // Recessed OLED-style display well for MATCH auto-gain readout.
    if (!layout.matchWell.isEmpty()) {
        const auto well = layout.matchWell.toFloat();
        g.setColour(palette.surfaceWell.brighter(0.03f));
        g.fillRoundedRectangle(well, radiusSmall);
        g.setGradientFill(juce::ColourGradient(palette.shadow.withAlpha(0.65f), well.getTopLeft(),
                                               palette.hairlineStrong.withAlpha(0.45f), well.getBottomLeft(), false));
        g.drawRoundedRectangle(well.reduced(0.5f), radiusSmall, 1.0f);
    }
}

void EditorDrawing::paintBalance() {
    const auto& palette = lookAndFeel.getPalette();
    const auto balance = static_cast<float>(state.yang - state.yin);
    const auto lean = balance < 0.0f ? palette.yin : palette.yang;
    constexpr float pi = juce::MathConstants<float>::pi;

    // Sculpted Yin-Yang harmonic balance core: recessed bezel with live opposing YIN/YANG perimeter arcs.
    if (!layout.balanceEmblem.isEmpty()) {
        const auto area = layout.balanceEmblem.toFloat();
        const auto centre = area.getCentre();
        const auto outerR = area.getWidth() * 0.5f - 1.0f;
        const auto arcR = outerR - 2.0f;
        const auto arcWidth = 2.6f;

        // Recessed outer housing.
        g.setColour(palette.surfaceWell);
        g.fillEllipse(area);
        g.setGradientFill(juce::ColourGradient(palette.shadow, area.getTopLeft(),
                                               palette.hairlineStrong.withAlpha(0.30f), area.getBottomRight(), false));
        g.drawEllipse(area.reduced(0.5f), 1.0f);

        // Opposing semicircle tracks (left = YIN, right = YANG), starting from bottom (pi) toward top (0/2pi).
        const auto gapAngle = 0.08f;
        juce::Path yinTrack, yangTrack;
        yinTrack.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, pi + gapAngle, 2.0f * pi - gapAngle, true);
        yangTrack.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, gapAngle, pi - gapAngle, true);
        g.setColour(palette.yinTrack);
        g.strokePath(yinTrack, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(palette.yangTrack);
        g.strokePath(yangTrack, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto sweepSpan = pi - 2.0f * gapAngle;
        const auto yinVal = juce::jlimit(0.0f, 1.0f, static_cast<float>(state.yin));
        const auto yangVal = juce::jlimit(0.0f, 1.0f, static_cast<float>(state.yang));
        const auto yinCol = state.bypassed ? palette.textMuted.withAlpha(0.45f) : palette.yin;
        const auto yangCol = state.bypassed ? palette.textMuted.withAlpha(0.45f) : palette.yang;
        if (yinVal > 0.005f) {
            juce::Path yinArc;
            yinArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f,
                                 pi + gapAngle, pi + gapAngle + yinVal * sweepSpan, true);
            if (!state.bypassed) {
                g.setColour(yinCol.withAlpha(0.20f));
                g.strokePath(yinArc, juce::PathStrokeType(arcWidth + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour(yinCol);
            g.strokePath(yinArc, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (yangVal > 0.005f) {
            juce::Path yangArc;
            yangArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f,
                                  pi - gapAngle - yangVal * sweepSpan, pi - gapAngle, true);
            if (!state.bypassed) {
                g.setColour(yangCol.withAlpha(0.20f));
                g.strokePath(yangArc, juce::PathStrokeType(arcWidth + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour(yangCol);
            g.strokePath(yangArc, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Minimal dark-anodized geometric Yin-Yang core disc, subtly tilted by balance lean.
        const auto coreR = arcR - 5.5f;
        const auto coreBounds = juce::Rectangle<float>(coreR * 2.0f, coreR * 2.0f).withCentre(centre);
        const auto tilt = state.bypassed ? 0.0f : balance * 0.42f;
        const auto darkLobe = palette.panel.darker(0.08f);
        const auto lightLobe = palette.controlTop.brighter(0.04f);

        g.setColour(darkLobe);
        g.fillEllipse(coreBounds);
        g.setGradientFill(juce::ColourGradient(lightLobe, coreBounds.getTopLeft(),
                                               palette.control, coreBounds.getBottomRight(), false));
        g.fillPath(taijiLightHalf(centre, coreR, tilt));

        // Subtle cool/warm eyes inside the opposing lobes.
        const auto eyeOffset = coreR * 0.5f;
        const auto eyeSize = coreR * 0.24f;
        const auto topEye = centre + juce::Point<float>(std::sin(tilt), -std::cos(tilt)) * eyeOffset;
        const auto bottomEye = centre + juce::Point<float>(-std::sin(tilt), std::cos(tilt)) * eyeOffset;
        g.setColour(state.bypassed ? palette.textMuted.withAlpha(0.45f) : palette.yin.withAlpha(0.70f + 0.30f * yinVal));
        g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre(topEye));
        g.setColour(state.bypassed ? palette.textMuted.withAlpha(0.35f) : palette.yang.withAlpha(0.70f + 0.30f * yangVal));
        g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre(bottomEye));

        g.setGradientFill(juce::ColourGradient(juce::Colour(0x30ffffff), coreBounds.getTopLeft(),
                                               palette.shadow.withAlpha(0.5f), coreBounds.getBottomRight(), false));
        g.drawEllipse(coreBounds.reduced(0.5f), 1.0f);
    }

    // Precision split centre-zero balance bar.
    const auto bar = layout.balanceBar.toFloat();
    const auto corner = bar.getHeight() * 0.5f;

    g.setColour(palette.surfaceWell);
    g.fillRoundedRectangle(bar.expanded(1.0f), corner + 1.0f);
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

    const auto halfWidth = bar.getWidth() * 0.5f;
    if (!state.bypassed && std::abs(balance) > 0.005f) {
        const auto span = juce::jlimit(0.0f, halfWidth, std::abs(balance) * halfWidth);
        const auto fill = balance < 0.0f
            ? juce::Rectangle<float>(bar.getCentreX() - span, bar.getY(), span, bar.getHeight())
            : juce::Rectangle<float>(bar.getCentreX(), bar.getY(), span, bar.getHeight());
        g.setColour(lean.withAlpha(0.24f));
        g.fillRoundedRectangle(fill.expanded(1.5f), corner + 1.5f);
        g.setColour(lean);
        g.fillRoundedRectangle(fill, corner);
    }

    // Crisp centre reference hairline.
    g.setColour(palette.textMuted.withAlpha(0.8f));
    g.fillRect(bar.getCentreX() - 0.5f, bar.getY() - 3.0f, 1.0f, bar.getHeight() + 6.0f);

    g.setColour(state.bypassed || std::abs(balance) < 0.005f ? palette.text : lean);
    g.setFont(lookAndFeel.captionFont(textValue, true));
    g.drawFittedText(state.balanceText, layout.balanceValueArea, juce::Justification::centred, 1);
}

void EditorDrawing::paintMeterScale() {
    const auto& palette = lookAndFeel.getPalette();
    // Each meter carries its dB scale and fine graduation ticks on the outer side only.
    g.setFont(lookAndFeel.captionFont(textCaption, false));
    for (const auto db : { 0, -12, -24, -36, -48, -60 }) {
        const auto y = static_cast<float>(layout.inputMeter.getY())
                     + YinYengMeter::yForDb(static_cast<float>(db), layout.inputMeter.getHeight());
        const auto isZero = db == 0;
        g.setColour(isZero ? palette.hairlineStrong : palette.hairline);
        g.drawHorizontalLine(static_cast<int>(std::round(y)),
                             static_cast<float>(layout.inputMeter.getX()) - 4.0f,
                             static_cast<float>(layout.inputMeter.getX()) - 1.0f);
        g.drawHorizontalLine(static_cast<int>(std::round(y)),
                             static_cast<float>(layout.outputMeter.getRight()) + 1.0f,
                             static_cast<float>(layout.outputMeter.getRight()) + 4.0f);
        g.setColour(isZero ? palette.text.withAlpha(0.85f) : palette.textMuted);
        const auto row = juce::Rectangle<float>(0.0f, y - 7.0f, static_cast<float>(meterScaleWidth), 14.0f);
        g.drawText(juce::String(db), row.withRightX(static_cast<float>(layout.inputMeter.getX()) - 6.0f),
                   juce::Justification::centredRight, false);
        g.drawText(juce::String(db), row.withX(static_cast<float>(layout.outputMeter.getRight()) + 6.0f),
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
