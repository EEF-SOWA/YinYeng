#include "EditorDrawing.h"
#include "Drawing.h"
#include "Meter.h"
#include "Tokens.h"

#include <cmath>

namespace yinyeng::ui {

using namespace tokens;

EditorDrawing::EditorDrawing(juce::Graphics& graphics, const YinYengLookAndFeel& lf,
                             const EditorLayout& editorLayout, juce::Rectangle<int> editorBounds,
                             State editorState)
    : g(graphics), lookAndFeel(lf), layout(editorLayout), bounds(editorBounds), state(editorState) {}

juce::Font EditorDrawing::captionFontFor(const YinYengLookAndFeel& lookAndFeelIn, const EditorLayout::Caption& caption) {
    return lookAndFeelIn.captionFont(caption.size, true);
}

void EditorDrawing::paint() {
    paintBackdrop();
    paintHeader();
    paintStrip();
    if (layout.hasContent()) {
        paintStageFrame();
        paintEmblem();
        paintMeterScale();
    }
    paintCaptions();
}

void EditorDrawing::paintBackdrop() {
    const auto& palette = lookAndFeel.getPalette();
    const auto canvas = bounds.toFloat();

    juce::ColourGradient backdrop(palette.slate.brighter(0.04f), canvas.getCentreX(), canvas.getY(),
                                  palette.backdropBottom, canvas.getCentreX(), canvas.getBottom(), false);
    g.setGradientFill(backdrop);
    g.fillRect(canvas);

    // A restrained lacquer-like vignette gives the flat vector surface a more
    // tactile, premium instrument feel without introducing image assets.
    juce::ColourGradient sheen(palette.antiqueGold.withAlpha(0.10f), canvas.getX(), canvas.getY(),
                               juce::Colours::transparentBlack, canvas.getRight() * 0.72f,
                               canvas.getBottom() * 0.42f, true);
    g.setGradientFill(sheen);
    g.fillRect(canvas);

    // The stage is a stretched taiji: ink and paper flow through one S-curve,
    // while the two macro controls act as the opposing poles.  The opacity is
    // intentionally restrained so the mark reads as a product signature rather
    // than a decorative background image.
    if (!layout.stageArea.isEmpty())
        drawTaijiField(g, layout.taijiField(), juce::MathConstants<float>::halfPi, palette,
                       static_cast<float>(state.yin), static_cast<float>(state.yang));

    // Soft polar glows behind each macro, coloured by their harmonic family.
    if (layout.hasContent()) {
        const auto glow = [this](juce::Rectangle<int> area, juce::Colour colour) {
            const auto centre = area.toFloat().getCentre();
            const auto radius = area.getWidth() * 0.95f;
            juce::ColourGradient halo(colour.withAlpha(0.16f), centre.x, centre.y,
                                      juce::Colours::transparentBlack, centre.x + radius, centre.y, true);
            g.setGradientFill(halo);
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        };
        glow(layout.yinMacro, palette.yinTint);
        glow(layout.yangMacro, palette.yangTint);
    }
}

void EditorDrawing::paintHeader() {
    const auto& palette = lookAndFeel.getPalette();
    // Header identity: the wordmark is locked to a small taiji stamp so the
    // reference is present even when the editor is collapsed to its minimum.
    auto header = layout.headerArea;
    const auto headerMidY = header.getCentreY() - 5.0f;
    const auto stamp = juce::Rectangle<float>(34.0f, 34.0f)
                           .withCentre({ header.getX() + 18.0f, headerMidY });
    drawTaiji(g, stamp, juce::MathConstants<float>::halfPi, palette,
              static_cast<float>(state.yin), static_cast<float>(state.yang));

    const auto wordmarkFont = lookAndFeel.titleFont(textWordmark);
    g.setColour(palette.porcelain);
    g.setFont(wordmarkFont);
    g.drawFittedText("YIN & YENG", header.withTrimmedLeft(48).withY(juce::roundToInt(headerMidY - 19.0f)).withHeight(38),
                     juce::Justification::centredLeft, 1);

    // Vermilion name seal after the wordmark, the one saturated accent on the sheet.
    const auto seal = juce::Rectangle<float>(20.0f, 36.0f)
                          .withCentre({ header.getX() + 48.0f + juce::GlyphArrangement::getStringWidth(wordmarkFont, "YIN & YENG") + 24.0f,
                                        headerMidY });
    g.setColour(palette.vermilion.withAlpha(0.92f));
    g.fillRoundedRectangle(seal, radiusSmall);
    g.setColour(palette.yangPaper);
    g.setFont(lookAndFeel.titleFont(textBody));
    drawVerticalText(g, juce::String::fromUTF8("陰陽"), seal.getCentre(), 15.0f);

    // A ruled line under the header with a deliberate break, as on a mounted scroll.
    {
        const auto rule = palette.antiqueGold.withAlpha(0.55f);
        const auto left = static_cast<float>(layout.headerArea.getX());
        const auto right = static_cast<float>(layout.headerArea.getRight());
        const auto headerY = static_cast<float>(layout.headerArea.getBottom()) + 6.0f;
        const auto gapX = left + (right - left) * 0.70f;
        g.setColour(rule);
        g.fillRect(left, headerY - 1.0f, 96.0f, 2.0f);
        g.fillRect(left, headerY, gapX - left, 1.0f);
        g.fillRect(gapX + 28.0f, headerY, right - gapX - 28.0f, 1.0f);
    }
}

void EditorDrawing::paintStrip() {
    const auto& palette = lookAndFeel.getPalette();
    // Strip modules: one surface, one radius, lit from the top left like the knobs.
    for (std::size_t i = 0; i < layout.stripModules.size(); ++i) {
        const auto module = layout.stripModules[i].toFloat().reduced(0.5f);
        g.setColour(palette.slate.brighter(0.08f).withAlpha(0.60f));
        g.fillRoundedRectangle(module, radiusMedium);
        g.setGradientFill(juce::ColourGradient(palette.yangPaper.withAlpha(0.45f),
                                               module.getTopLeft(), palette.ink.withAlpha(0.30f),
                                               module.getBottomRight(), false));
        g.drawRoundedRectangle(module, radiusMedium, 1.0f);
    }
}

void EditorDrawing::paintStageFrame() {
    const auto& palette = lookAndFeel.getPalette();
    // Geon-gon-gam-ri, laid out as on the Taegukgi: geon upper left, gam
    // upper right, ri lower left, gon lower right, each turned to face the
    // centre. The stage corners carry them as a frame for the whole
    // instrument, so the taiji at the centre reads as the heart of it.
    struct Gwae { const char* bits; float angle; }; // angle in turns of pi, clockwise from up
    static const Gwae gwae[4] = { { "111", -0.25f }, { "010", 0.25f },
                                  { "000", 0.75f }, { "101", -0.75f } };
    {
        const auto glyphHalf = layout.gwaeHalf();
        const auto corners = layout.gwaeCorners();
        // Raised gilt bars: drop shadow, lit upper edge, then a metal face lit from the top left.
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const auto corner = corners[i];
            const auto glyph = trigramGlyph(glyphHalf, gwae[i].bits)
                                   .createPathWithRoundedCorners(glyphHalf * 0.06f);
            const auto place = juce::AffineTransform::rotation(gwae[i].angle * juce::MathConstants<float>::pi)
                                   .translated(corner);
            g.setColour(palette.ink.withAlpha(0.75f));
            g.fillPath(glyph, place.translated(1.2f, 1.8f));
            g.setColour(palette.antiqueGold.brighter(0.9f));
            g.fillPath(glyph, place.translated(-0.5f, -0.7f));
            g.setGradientFill(juce::ColourGradient(palette.antiqueGold.brighter(0.25f),
                                                   corner.x - glyphHalf, corner.y - glyphHalf,
                                                   palette.antiqueGold.darker(0.75f),
                                                   corner.x + glyphHalf, corner.y + glyphHalf, false));
            g.fillPath(glyph, place);
        }
    }

    // Pillar couplets down the stage edges, between the corner gwae: the
    // family in its own tint, its harmonic order (odd / even) beneath.
    {
        const auto glyphHalf = layout.gwaeHalf();
        const auto corners = layout.gwaeCorners();
        const auto big = glyphHalf * 1.25f;
        const auto small = juce::jmax(11.0f, glyphHalf * 0.62f);
        const auto centreY = static_cast<float>(layout.stageArea.getCentreY());
        const auto top = centreY - big * 0.5f - 12.0f;
        const auto bottom = centreY + big * 0.5f + small + 16.0f;
        const auto reach = glyphHalf * 1.8f;
        struct Pillar { float x; const char* family; const char* order; juce::Colour tint; };
        for (const auto& pillar : { Pillar { corners[0].x, "陰", "奇", palette.yinTint },
                                    Pillar { corners[1].x, "陽", "偶", palette.yangTint } }) {
            g.setColour(pillar.tint.withAlpha(0.90f));
            g.setFont(lookAndFeel.titleFont(big));
            drawVerticalText(g, juce::String::fromUTF8(pillar.family), { pillar.x, centreY }, big);
            g.setColour(palette.muted);
            g.setFont(lookAndFeel.titleFont(small));
            drawVerticalText(g, juce::String::fromUTF8(pillar.order),
                             { pillar.x, centreY + big * 0.5f + 6.0f + small * 0.5f }, small);
            g.setColour(palette.antiqueGold.withAlpha(0.45f));
            g.fillRect(pillar.x - 0.5f, corners[0].y + reach, 1.0f, juce::jmax(0.0f, top - corners[0].y - reach));
            g.fillRect(pillar.x - 0.5f, bottom, 1.0f, juce::jmax(0.0f, corners[3].y - reach - bottom));
        }
    }
}

// Central taiji emblem between the two macros. This is the live balance
// seal; the watermark is its larger, structural echo.
void EditorDrawing::paintEmblem() {
    const auto& palette = lookAndFeel.getPalette();
    const auto emblem = layout.emblemArea;
    const auto side = emblem.getWidth();
    // A soft aura and a cast shadow lift the emblem off the stage.
    const auto centre = emblem.getCentre();
    juce::ColourGradient aura(palette.antiqueGold.withAlpha(0.26f), centre.x, centre.y,
                              palette.antiqueGold.withAlpha(0.0f), centre.x + side * 0.66f, centre.y, true);
    g.setGradientFill(aura);
    g.fillEllipse(emblem.expanded(side * 0.16f));
    juce::Path disc;
    disc.addEllipse(emblem);
    juce::DropShadow(palette.ink.withAlpha(0.45f), juce::roundToInt(side * 0.07f),
                     { juce::roundToInt(side * 0.02f), juce::roundToInt(side * 0.035f) }).drawForPath(g, disc);

    const auto balance = static_cast<float>(state.yang - state.yin);
    const auto turn = balance * juce::MathConstants<float>::halfPi;
    drawTaiji(g, emblem, turn, palette, static_cast<float>(state.yin), static_cast<float>(state.yang));
    g.setGradientFill(juce::ColourGradient(palette.antiqueGold.brighter(0.9f), emblem.getTopLeft(),
                                           palette.antiqueGold.darker(0.75f), emblem.getBottomRight(), false));
    g.drawEllipse(emblem.reduced(1.0f), 2.0f);

    // Balance gauge over the top half: the marker turns exactly as far as the taiji does.
    const auto gaugeRadius = side * 0.535f;
    const auto arc = [&](float from, float to, juce::Colour colour, float width) {
        juce::Path path;
        path.addCentredArc(centre.x, centre.y, gaugeRadius, gaugeRadius, 0.0f, from, to, true);
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc(-juce::MathConstants<float>::halfPi, 0.0f, palette.yinTrack, 3.0f);
    arc(0.0f, juce::MathConstants<float>::halfPi, palette.yangTrack, 3.0f);
    const auto lean = balance < 0.0f ? palette.yinTint : palette.yangTint;
    if (std::abs(balance) > 0.005f)
        arc(juce::jmin(0.0f, turn), juce::jmax(0.0f, turn), lean, 4.0f);
    const auto marker = centre + juce::Point<float>(std::sin(turn), -std::cos(turn)) * gaugeRadius;
    g.setColour(palette.porcelain);
    g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(marker));
    g.setColour(palette.slate);
    g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(marker));

    g.setColour(palette.muted);
    g.setFont(lookAndFeel.captionFont(textCaption, true));
    g.drawFittedText("BALANCE", layout.balanceArea, juce::Justification::centred, 1);
    g.setColour(state.bypassed || std::abs(balance) < 0.005f ? palette.porcelain : lean);
    g.setFont(lookAndFeel.captionFont(textValue, true));
    g.drawFittedText(state.balanceText, layout.balanceValueArea, juce::Justification::centred, 1);
}

void EditorDrawing::paintMeterScale() {
    const auto& palette = lookAndFeel.getPalette();
    // Each meter carries its dB scale on the outer side only, on its own mapping.
    g.setColour(palette.muted);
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
        auto captionColour = palette.muted;
        switch (caption.role) {
            case EditorLayout::Caption::Role::plain: break;
            case EditorLayout::Caption::Role::yin: captionColour = palette.yinTint.withAlpha(0.90f); break;
            case EditorLayout::Caption::Role::yinHarmonics: captionColour = palette.yinTint.withAlpha(0.82f); break;
            case EditorLayout::Caption::Role::yang: captionColour = palette.yangTint.withAlpha(0.92f); break;
            case EditorLayout::Caption::Role::yangHarmonics: captionColour = palette.yangTint.withAlpha(0.84f); break;
        }
        g.setColour(captionColour);
        g.setFont(captionFontFor(lookAndFeel, caption));
        g.drawFittedText(caption.text, caption.area,
                         caption.centred ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

} // namespace yinyeng::ui
