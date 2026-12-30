#include "EditorDrawing.h"
#include "Meter.h"
#include "Tokens.h"

#include <cmath>

namespace yinyeng::ui {

using namespace tokens;

namespace {
// Geometrically exact S-curve Yin-Yang half-disc path (the light lobe), rotated by `rotation`.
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

// Small filled rotated diamond used as the centre ornament of gilt rules.
void fillDiamond(juce::Graphics& g, juce::Point<float> centre, float halfSide, juce::Colour colour) {
    juce::Path diamond;
    diamond.startNewSubPath(centre.x, centre.y - halfSide);
    diamond.lineTo(centre.x + halfSide, centre.y);
    diamond.lineTo(centre.x, centre.y + halfSide);
    diamond.lineTo(centre.x - halfSide, centre.y);
    diamond.closeSubPath();
    g.setColour(colour);
    g.fillPath(diamond);
}
} // namespace

EditorDrawing::EditorDrawing(juce::Graphics& graphics, const YinYengLookAndFeel& lf,
                             const EditorLayout& editorLayout, const State& editorState)
    : g(graphics), lookAndFeel(lf), layout(editorLayout), state(editorState),
      clip(graphics.getClipBounds()) {}

void EditorDrawing::paint() {
    paintBackdrop();
    if (clip.intersects(layout.headerArea))
        paintHeader();
    if (clip.intersects(layout.yinTitleArea) || clip.intersects(layout.yangTitleArea))
        paintMacroTitles();
    paintStageChrome();
    if (clip.intersects(layout.stripArea))
        paintStrip();
    if (layout.hasContent()) {
        if (clip.intersects(layout.balanceRow))
            paintBalance();
        if (clip.intersects(layout.previewWell))
            paintHarmonicPreview();
        if (clip.intersects(layout.inputMeter.getUnion(layout.outputMeter).expanded(2, 8)))
            paintMeterScale();
    }
    paintCaptions();
}

void EditorDrawing::paintBackdrop() {
    const auto b = layout.bounds.toFloat();
    // Stretched opaque 64x64 linear gradient texture with fast bilinear filtering.
    juce::Graphics::ScopedSaveState saved(g);
    g.setOpacity(1.0f);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(lookAndFeel.getBackdropTile(), b);
}

void EditorDrawing::paintHeader() {
    const auto& palette = lookAndFeel.getPalette();
    const auto row = layout.wordmarkArea;
    const auto rowCentreY = row.toFloat().getCentreY();
    const auto markSize = static_cast<float>(taijiMark);
    const auto radius = markSize * 0.5f;
    const auto markCentre = juce::Point<float>(row.getX() + radius, rowCentreY);
    const auto mark = juce::Rectangle<float>(markSize, markSize).withCentre(markCentre);

    // Crisp geometric Taiji mark in monochrome hanji and sumi.
    g.setColour(palette.text);
    g.fillEllipse(mark);
    g.setColour(palette.background);
    g.fillPath(taijiLightHalf(markCentre, radius - 0.5f, 0.0f));
    const auto eyeSize = radius * 0.34f;
    g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre({ markCentre.x, markCentre.y - radius * 0.5f }));
    g.setColour(palette.text);
    g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre({ markCentre.x, markCentre.y + radius * 0.5f }));

    // Wordmark and seal share one baseline row; anchor the seal at a fixed 8 px gap after the text.
    const auto textArea = layout.wordmarkArea.withTrimmedLeft(static_cast<int>(markSize) + space8);
    const auto wordFont = lookAndFeel.wordmarkFont(layout.metrics->wordmark).withExtraKerningFactor(0.03f);
    g.setColour(palette.text);
    g.setFont(wordFont);
    g.drawFittedText("YIN & YENG", textArea, juce::Justification::centredLeft, 1);

    const auto renderedWordW = static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(wordFont, "YIN & YENG")));
    const auto sealX = juce::jmin(layout.wordmarkArea.getRight() - sealWidth - space4,
                                  textArea.getX() + renderedWordW + space8);
    const auto sealBounds = juce::Rectangle<int>(sealX, layout.sealArea.getY(), sealWidth, sealHeight);
    const auto seal = sealBounds.toFloat();
    g.setColour(palette.alert.withAlpha(0.85f));
    g.fillRoundedRectangle(seal, 2.0f);
    g.setColour(palette.text.withAlpha(0.92f));
    g.setFont(lookAndFeel.wordmarkFont(9.5f));
    juce::Graphics::ScopedSaveState sealState(g);
    g.setOrigin(sealBounds.getPosition());
    g.drawFittedText(juce::String::fromUTF8("\xe9\x99\xb0"), 0, -1, sealWidth, static_cast<int>(seal.getHeight() / 2 + 1),
                     juce::Justification::centred, 1, 0.0f);
    g.drawFittedText(juce::String::fromUTF8("\xe9\x99\xbd"), 0, static_cast<int>(seal.getHeight() / 2 - 1), sealWidth,
                     static_cast<int>(seal.getHeight() / 2 + 1), juce::Justification::centred, 1, 0.0f);
}

void EditorDrawing::paintMacroTitles() {
    const auto& palette = lookAndFeel.getPalette();
    const auto alpha = state.params.bypassed ? 0.55f : 1.0f;
    auto drawTitle = [&](juce::Rectangle<int> area, const char* latin, const juce::String& glyph, juce::Colour colour) {
        if (area.isEmpty() || !clip.intersects(area))
            return;
        const auto latinFont = lookAndFeel.captionFont(layout.metrics->title, true);
        const auto hanjaFont = lookAndFeel.wordmarkFont(layout.metrics->title);
        const auto latinWidth = juce::GlyphArrangement::getStringWidth(latinFont, latin);
        const auto glyphWidth = juce::GlyphArrangement::getStringWidth(hanjaFont, glyph);
        const auto gap = space4;
        const auto total = latinWidth + gap + glyphWidth;
        const auto x = static_cast<float>(area.getCentreX()) - total * 0.5f;
        const auto baseline = area.getCentreY() + juce::roundToInt((latinFont.getAscent() - latinFont.getDescent()) * 0.5f);
        g.setColour(colour.withMultipliedAlpha(alpha));
        g.setFont(latinFont);
        g.drawSingleLineText(latin, juce::roundToInt(x), baseline);
        g.setColour(colour.withAlpha(0.85f * alpha));
        g.setFont(hanjaFont);
        g.drawSingleLineText(glyph, juce::roundToInt(x + latinWidth + gap), baseline);
    };
    drawTitle(layout.yinTitleArea, "YIN", juce::String::fromUTF8("\xe9\x99\xb0"), palette.yin);
    drawTitle(layout.yangTitleArea, "YANG", juce::String::fromUTF8("\xe9\x99\xbd"), palette.yang);
}

void EditorDrawing::paintStageChrome() {
    const auto& palette = lookAndFeel.getPalette();
    const auto headerRuleBounds = juce::Rectangle<int>(layout.headerArea.getX(), layout.headerRuleY - 4,
                                                       layout.headerArea.getWidth(), 9);
    if (clip.intersects(headerRuleBounds)) {
        const auto headerLeft = static_cast<float>(layout.headerArea.getX());
        const auto headerRight = static_cast<float>(layout.headerArea.getRight());
        const auto ruleY = static_cast<float>(layout.headerRuleY);
        // 1 px gilt rule under the header with a centred diamond break aligned to the stage axis.
        const auto midX = 0.5f * (headerLeft + headerRight);
        const auto breakStart = midX - space16;
        const auto breakEnd = midX + space16;
        g.setColour(palette.giltRule);
        g.fillRect(headerLeft, ruleY, breakStart - headerLeft, 1.0f);
        g.fillRect(breakEnd, ruleY, headerRight - breakEnd, 1.0f);
        fillDiamond(g, { midX, ruleY + 0.5f }, 3.0f, palette.giltRule);
    }

    // Gilt separator with centred diamond between the harmonic preview tier and the level bridge.
    if (!layout.previewDivider.isEmpty() && clip.intersects(layout.previewDivider.expanded(0, 6))) {
        const auto divider = layout.previewDivider.toFloat();
        const auto lineY = divider.getCentreY() - 0.5f;
        const auto midX = divider.getCentreX();
        g.setColour(palette.giltRule);
        g.fillRect(divider.getX(), lineY, midX - space12 - divider.getX(), 1.0f);
        g.fillRect(midX + space12, lineY, divider.getRight() - midX - space12, 1.0f);
        g.setColour(palette.background);
        fillDiamond(g, { midX, lineY + 0.5f }, 5.0f, palette.background);
        fillDiamond(g, { midX, lineY + 0.5f }, 3.5f, palette.giltRule);
    }
}

void EditorDrawing::paintStrip() {
    const auto& palette = lookAndFeel.getPalette();
    const auto strip = layout.stripArea.toFloat();
    g.setGradientFill(juce::ColourGradient(palette.panelTop, strip.getTopLeft(),
                                           palette.panel, strip.getBottomLeft(), false));
    g.fillRoundedRectangle(strip, radiusMedium);
    g.setColour(palette.giltRule);
    g.fillRect(strip.getX() + radiusMedium, strip.getY(), strip.getWidth() - radiusMedium * 2.0f, 1.0f);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(strip.reduced(0.5f), radiusMedium, 1.0f);

    // Hairline dividers between TRIM, CHARACTER and LEVEL MATCH groups.
    const auto dividerTop = strip.getY() + space16;
    const auto dividerHeight = strip.getHeight() - space32;
    g.setColour(palette.hairline);
    g.fillRect(static_cast<float>(layout.stripDividerX), dividerTop, 1.0f, dividerHeight);
    g.fillRect(static_cast<float>(layout.matchDividerX), dividerTop, 1.0f, dividerHeight);

    // Recessed MATCH well, with its caption sitting directly above the level-match pair.
    const auto well = layout.compensationReadout.toFloat();
    g.setColour(palette.surfaceWell);
    g.fillRoundedRectangle(well, radiusSmall);
    g.setGradientFill(juce::ColourGradient(palette.shadow.withAlpha(0.55f), well.getTopLeft(),
                                           palette.hairlineStrong.withAlpha(0.35f), well.getBottomLeft(), false));
    g.drawRoundedRectangle(well.reduced(0.5f), radiusSmall, 1.0f);
}

void EditorDrawing::paintBalance() {
    const auto& palette = lookAndFeel.getPalette();
    const auto balance = static_cast<float>(state.params.yang - state.params.yin);
    const auto lean = balance < 0.0f ? palette.yin : palette.yang;
    constexpr float pi = juce::MathConstants<float>::pi;
    const auto dim = state.params.bypassed;

    // Compact geometric Taiji emblem: celadon and gilt opposing arcs around a sumi/porcelain disc.
    {
        const auto area = layout.balanceEmblem.toFloat();
        const auto centre = area.getCentre();
        const auto outerR = area.getWidth() * 0.5f - 1.0f;
        const auto arcR = outerR - 1.5f;
        const auto arcWidth = 2.2f;
        const auto gapAngle = 0.16f;
        const auto sweepSpan = pi - 2.0f * gapAngle;
        const auto yinVal = dim ? 0.0f : juce::jlimit(0.0f, 1.0f, static_cast<float>(state.params.yin));
        const auto yangVal = dim ? 0.0f : juce::jlimit(0.0f, 1.0f, static_cast<float>(state.params.yang));

        juce::Path yinTrack, yangTrack;
        yinTrack.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, pi + gapAngle, 2.0f * pi - gapAngle, true);
        yangTrack.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, gapAngle, pi - gapAngle, true);
        g.setColour(palette.yinTrack);
        g.strokePath(yinTrack, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(palette.yangTrack);
        g.strokePath(yangTrack, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto drawArc = [&](float from, float to, juce::Colour colour) {
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, from, to, true);
            g.setColour(colour);
            g.strokePath(arc, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        if (yinVal > 0.005f)
            drawArc(pi + gapAngle, pi + gapAngle + yinVal * sweepSpan, palette.yin);
        if (yangVal > 0.005f)
            drawArc(pi - gapAngle - yangVal * sweepSpan, pi - gapAngle, palette.yang);

        const auto coreR = arcR - 4.0f;
        const auto coreBounds = juce::Rectangle<float>(coreR * 2.0f, coreR * 2.0f).withCentre(centre);
        const auto tilt = dim ? 0.0f : balance * 0.55f;
        g.setColour(palette.sumiCapTop);
        g.fillEllipse(coreBounds);
        g.setColour(palette.porcelainCapBottom);
        g.fillPath(taijiLightHalf(centre, coreR, tilt));
        const auto eyeOffset = coreR * 0.5f;
        const auto eyeSize = coreR * 0.26f;
        const auto dir = juce::Point<float>(std::sin(tilt), -std::cos(tilt));
        g.setColour(palette.porcelainCapTop);
        g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre(centre + dir * eyeOffset));
        g.setColour(palette.sumiCapBottom);
        g.fillEllipse(juce::Rectangle<float>(eyeSize, eyeSize).withCentre(centre - dir * eyeOffset));
    }

    // Live balance text beside the emblem.
    const auto textColour = dim ? palette.textMuted
                                : (std::abs(balance) < 0.005f ? palette.text : lean);
    g.setColour(textColour);
    g.setFont(lookAndFeel.captionFont(layout.metrics->trim, true));
    g.drawFittedText(state.balanceText, layout.balanceValueArea, juce::Justification::centredLeft, 1, 0.8f);
}

void EditorDrawing::paintHarmonicPreview() {
    HarmonicPreview::paint(g, layout.previewWell, lookAndFeel, state.preview, state.params);
}

std::vector<std::pair<int, juce::Rectangle<int>>> EditorDrawing::meterScaleLabelBoxes(
    juce::Rectangle<int> meterBounds, juce::Rectangle<int> scaleBounds, float scaleFontSize) {
    const auto height = meterBounds.getHeight();
    const auto yFor = [&](int db) {
        return std::round(static_cast<float>(meterBounds.getY()) + YinYengMeter::yForDb(static_cast<float>(db), height));
    };
    const auto labelHeight = scaleFontSize + 2.0f;
    const auto tickInset = 10.0f;
    const auto boxFor = [&](int db) {
        const auto centred = yFor(db);
        const auto midY = juce::jlimit(static_cast<float>(scaleBounds.getY()) + labelHeight * 0.5f - 1.0f,
                                       static_cast<float>(scaleBounds.getBottom()) - labelHeight * 0.5f + 1.0f, centred);
        return juce::Rectangle<int>(static_cast<int>(scaleBounds.getX() + tickInset),
                                    static_cast<int>(std::round(midY - labelHeight * 0.5f)),
                                    static_cast<int>(scaleBounds.getWidth() - tickInset * 2.0f),
                                    static_cast<int>(labelHeight));
    };
    const auto hasClearance = [&](juce::Rectangle<int> candidate, const std::vector<std::pair<int, juce::Rectangle<int>>>& placed) {
        const auto padded = candidate.expanded(0, 3);
        for (const auto& entry : placed)
            if (padded.intersects(entry.second))
                return false;
        return true;
    };

    std::vector<std::pair<int, juce::Rectangle<int>>> boxes;
    const auto zeroBox = boxFor(0);
    boxes.emplace_back(0, zeroBox);
    const auto plusTwelve = boxFor(12);
    if (plusTwelve.getBottom() + 3 <= zeroBox.getY())
        boxes.emplace_back(12, plusTwelve);
    const bool sparse = (yFor(-12) - yFor(0)) < (labelHeight + space8);
    const std::initializer_list<int> candidates = sparse ? std::initializer_list<int> { -12, -36, -60 }
                                                         : std::initializer_list<int> { -12, -24, -36, -48, -60 };
    for (const int db : candidates) {
        const auto candidate = boxFor(db);
        if (hasClearance(candidate, boxes))
            boxes.emplace_back(db, candidate);
    }
    return boxes;
}

void EditorDrawing::paintMeterScale() {
    const auto& palette = lookAndFeel.getPalette();
    const auto& inBounds = layout.inputMeter;
    const auto& outBounds = layout.outputMeter;
    const auto height = inBounds.getHeight();
    const auto scale = layout.meterScale;
    const auto lineLeft = static_cast<float>(inBounds.getX());
    const auto lineRight = static_cast<float>(outBounds.getRight());
    const auto yFor = [&](int db) {
        return std::round(static_cast<float>(inBounds.getY()) + YinYengMeter::yForDb(static_cast<float>(db), height));
    };
    const auto font = lookAndFeel.captionFont(layout.metrics->scale, false);

    // Ticks on the shared scale column edges; the 0 dBFS line is drawn across the whole bridge after.
    for (int db = -60; db <= 12; db += 12) {
        const auto y = yFor(db);
        g.setColour(db == 0 ? palette.giltRule : palette.hairlineStrong);
        g.drawHorizontalLine(static_cast<int>(y), scale.getX(), scale.getX() + 4.0f);
        g.drawHorizontalLine(static_cast<int>(y), scale.getRight() - 4.0f, scale.getRight());
    }

    // One continuous 0 dBFS gilt reference line from the left meter in to the right meter out.
    const auto zeroLineY = static_cast<float>(inBounds.getY()) + YinYengMeter::yForDb(0.0f, height);
    g.setColour(palette.giltRule);
    g.fillRect(lineLeft, zeroLineY - 0.5f, lineRight - lineLeft, 1.0f);

    const auto labelFor = [](int db) { return db > 0 ? "+" + juce::String(db) : juce::String(db); };
    const auto boxes = meterScaleLabelBoxes(inBounds, scale, layout.metrics->scale);
    for (const auto& [db, box] : boxes) {
        if (db == 0)
            continue;
        g.setColour(palette.textMuted);
        g.setFont(font);
        g.drawText(labelFor(db), box, juce::Justification::centred, false);
    }
    for (const auto& [db, box] : boxes) {
        if (db != 0)
            continue;
        // Small background pill so the 0 dBFS line cleanly meets the label without striking through it.
        g.setColour(palette.background);
        g.fillRoundedRectangle(box.toFloat().reduced(2.0f, 1.0f).expanded(3.0f, 0.0f), 3.0f);
        g.setColour(palette.text);
        g.setFont(font);
        g.drawText(labelFor(db), box, juce::Justification::centred, false);
    }
}

void EditorDrawing::paintCaptions() {
    const auto& palette = lookAndFeel.getPalette();
    for (const auto& caption : layout.captions) {
        if (!clip.intersects(caption.area))
            continue;
        auto colour = palette.textMuted;
        auto text = caption.text;
        // OUTPUT above 0 dB drives the tape stage: the strip caption joins the gilt cue.
        if (text == "OUTPUT" && state.params.outputDb > 0.05) {
            colour = palette.yang;
            text = juce::String::fromUTF8("OUT \xc2\xb7 TAPE");
        } else if (state.params.bypassed && (text == "ODD HARMONICS" || text == "EVEN HARMONICS")) {
            colour = colour.withMultipliedAlpha(0.55f);
        }
        g.setColour(colour);
        g.setFont(lookAndFeel.captionFont(caption.size, true));
        g.drawFittedText(text, caption.area,
                         caption.centred ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

} // namespace yinyeng::ui
