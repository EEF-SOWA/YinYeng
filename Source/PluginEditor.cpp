#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace {
YinYengPalette paletteFor(YinYengLookAndFeel::Skin skin) {
    switch (skin) {
        case YinYengLookAndFeel::Skin::celadon:
            return { juce::Colour(0xff17231f), juce::Colour(0xff425d53), juce::Colour(0xfff5f2df),
                     juce::Colour(0xffa8b4a4), juce::Colour(0xff2f9f88), juce::Colour(0xffcce7a7),
                     juce::Colour(0xffe8efd0), juce::Colour(0x33343a34), juce::Colour(0xffb86e48),
                     juce::Colour(0xffc8b279),
                     juce::Colour(0xff30483e), juce::Colour(0xff617c58), juce::Colour(0xff304c40), juce::Colour(0xff14231c), juce::Colour(0xff344a3e) };
        case YinYengLookAndFeel::Skin::vermilion:
            return { juce::Colour(0xff120b0b), juce::Colour(0xff2b1717), juce::Colour(0xffffeee5),
                     juce::Colour(0xffc9a59b), juce::Colour(0xffffb35a), juce::Colour(0xffff7768),
                     juce::Colour(0xffffd3c7), juce::Colour(0x33fff0e8), juce::Colour(0xffd84b3f),
                     juce::Colour(0xffd7ae67),
                     juce::Colour(0xff392326), juce::Colour(0xff89554b), juce::Colour(0xff381f20), juce::Colour(0xff170c10), juce::Colour(0xff42282b) };
        case YinYengLookAndFeel::Skin::moonlight:
            return { juce::Colour(0xff080b1a), juce::Colour(0xff161f3d), juce::Colour(0xffe8eeff),
                     juce::Colour(0xff8c9bc1), juce::Colour(0xff7de3ff), juce::Colour(0xffc0b4ff),
                     juce::Colour(0xffd9d6ff), juce::Colour(0x333d4b70), juce::Colour(0xffb15cff),
                     juce::Colour(0xffb5a7e8),
                     juce::Colour(0xff273252), juce::Colour(0xff605d89), juce::Colour(0xff202e52), juce::Colour(0xff090e24), juce::Colour(0xff2b3556) };
        case YinYengLookAndFeel::Skin::trigram:
            // docs/ui-concepts/2026-10-17/05-trigram-night: indigo night field,
            // moon-pale glyphs, muted slate for secondary text.
            return { juce::Colour(0xff0a0e19), juce::Colour(0xff1c2440), juce::Colour(0xffe9e4d3),
                     juce::Colour(0xff9aa5c2), juce::Colour(0xffe9e4d3), juce::Colour(0xfffbf7ea),
                     juce::Colour(0xffcfc9b4), juce::Colour(0x552a3350), juce::Colour(0xffb24a35),
                     juce::Colour(0xff9aa5c2),
                     juce::Colour(0xff2a3350), juce::Colour(0xffcfc9b4), juce::Colour(0xff161d33), juce::Colour(0xff0a0e19), juce::Colour(0xff4a5878) };
        case YinYengLookAndFeel::Skin::jade:
        default:
            return { juce::Colour(0xff090f11), juce::Colour(0xff142326), juce::Colour(0xffeef8f2),
                     juce::Colour(0xff8ca9a2), juce::Colour(0xff57dfc1), juce::Colour(0xffa9efd2),
                     juce::Colour(0xffdcefe5), juce::Colour(0x22ffffff), juce::Colour(0xffc9825b),
                     juce::Colour(0xffc9a86a),
                     juce::Colour(0xff232833), juce::Colour(0xff527569), juce::Colour(0xff172d2d), juce::Colour(0xff071113), juce::Colour(0xff2a303c) };
    }
}

constexpr float rotaryStart = juce::MathConstants<float>::pi * 1.25f;
constexpr float rotaryEnd   = juce::MathConstants<float>::pi * 2.75f;

// Layout and type tokens. Every gap in the editor is one of these values so
// the panel reads as one engineered faceplate instead of hand-placed parts.
namespace layout {
constexpr int xs = 4;
constexpr int sm = 8;
constexpr int md = 12;
constexpr int lg = 16;
constexpr int xl = 24;
constexpr int margin = xl;
constexpr int sectionGap = lg;
constexpr int modulePadding = lg;
constexpr int labelHeight = 12;
constexpr int labelGap = xs;
constexpr int headerHeight = 48;
constexpr int stripHeight = 112;
constexpr int controlHeight = 30;
constexpr int toggleHeight = 24;
constexpr int meterWidth = 28;
constexpr int macroValueHeight = 28;
constexpr int trimValueHeight = 16;
constexpr int moduleCorner = 12;

constexpr int snap(int value) noexcept { return value - (value % xs); }
constexpr int evenFloor(int value) noexcept { return value - (value % 2); }
} // namespace layout

namespace typescale {
constexpr float caption = 10.5f;
constexpr float label = 11.5f;
constexpr float body = 13.0f;
constexpr float value = 20.0f;
constexpr float title = 24.0f;
} // namespace typescale

juce::Font uiFont(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Colour roleTint(int role, const YinYengPalette& palette) {
    if (role == YinYengLookAndFeel::macroYin)
        return palette.yinTint;
    if (role == YinYengLookAndFeel::macroYang)
        return palette.yangTint;
    return palette.porcelain.withAlpha(0.85f);
}

int roleOf(const juce::Slider& slider) {
    return static_cast<int>(slider.getProperties().getWithDefault("macroRole", 0));
}

// One bagua trigram centred at the origin: three horizontal yao strokes.
// bits[2] is the top line (build.py draws reversed(bits) top-down); '1' is a
// solid yang stroke, '0' two broken yin halves.
juce::Path trigramGlyph(float half, const char* bits) {
    juce::Path glyph;
    const float h = juce::jmax(1.6f, half * 0.26f);
    for (int k = 0; k < 3; ++k) {
        const float yy = -half * 0.62f + k * half * 0.62f - h * 0.5f;
        const float gap = half * 0.22f;
        if (bits[2 - k] == '1') {
            glyph.addRectangle(-half, yy, half * 2.0f, h);
        } else {
            glyph.addRectangle(-half, yy, half - gap, h);
            glyph.addRectangle(gap, yy, half - gap, h);
        }
    }
    return glyph;
}

// Trigram-night macro dial: eight upright trigrams as the scale (lit up to
// the value), a moon disc body, and a moon-bead indicator. Radii are the
// concept's fractions of the dial radius.
void drawTrigramDial(juce::Graphics& g, juce::Point<float> centre, float radius,
                     float sliderPos, float startAngle, float endAngle,
                     int role, const YinYengPalette& palette, bool focused) {
    static const char* order[8] = { "000", "100", "010", "110", "001", "101", "011", "111" };
    const bool yin = role == YinYengLookAndFeel::macroYin;
    for (int i = 0; i < 8; ++i) {
        const auto proportion = static_cast<float>(i) / 7.0f;
        const auto tickAngle = startAngle + proportion * (endAngle - startAngle);
        const auto bits = order[yin ? i : 7 - i];
        const auto lit = proportion <= sliderPos + 1.0e-6f;
        const auto pos = centre + juce::Point<float>(std::sin(tickAngle),
                                                     -std::cos(tickAngle)) * (radius * 1.066f);
        g.setColour(palette.porcelain.withAlpha(lit ? 0.95f : 0.28f));
        g.fillPath(trigramGlyph(radius * 0.082f, bits),
                   juce::AffineTransform::translation(pos));
    }

    const auto discRadius = radius * 0.803f;
    const auto disc = juce::Rectangle<float>(discRadius * 2.0f, discRadius * 2.0f).withCentre(centre);
    const auto faceTop = yin ? palette.slate.brighter(0.12f) : palette.yangTint;
    const auto faceBottom = yin ? palette.ink : palette.yangPaper;
    juce::ColourGradient face(faceTop, centre.x - discRadius * 0.25f, centre.y - discRadius * 0.3f,
                              faceBottom, centre.x + discRadius * 0.5f, centre.y + discRadius * 0.6f, false);
    g.setGradientFill(face);
    g.fillEllipse(disc);
    if (yin) {
        g.setColour(palette.porcelain.withAlpha(0.5f));
        g.drawEllipse(disc, 1.0f);
    }

    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto indicator = yin ? palette.porcelain : palette.ink.brighter(0.06f);
    const auto arcRadius = radius * 0.721f;
    juce::Path value;
    value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
    g.setColour(indicator.withAlpha(0.22f));
    g.strokePath(value, juce::PathStrokeType(radius * 0.041f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
    g.setColour(indicator);
    g.strokePath(value, juce::PathStrokeType(radius * 0.018f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    const auto tip = centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * (radius * 0.639f);
    g.setColour(indicator.withAlpha(0.3f));
    g.drawEllipse(juce::Rectangle<float>(radius * 0.164f, radius * 0.164f).withCentre(tip), radius * 0.008f);
    g.setColour(indicator);
    g.fillEllipse(juce::Rectangle<float>(radius * 0.098f, radius * 0.098f).withCentre(tip));
    g.setColour(faceTop.withAlpha(0.9f));
    g.fillEllipse(juce::Rectangle<float>(radius * 0.030f, radius * 0.030f).withCentre(tip));
    const auto rimA = centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * (radius * 0.787f);
    const auto rimB = centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * arcRadius;
    g.setColour(indicator);
    g.drawLine({ rimA, rimB }, radius * 0.020f);

    if (focused) {
        g.setColour(palette.porcelain.withAlpha(0.55f));
        g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre).reduced(1.0f), 1.4f);
    }
}

// The yin comma-half of a taiji glyph, centred at the origin with radius r.
// Shared by the central emblem and every macro dial face so the whole stage
// reads as fragments of one taiji rather than a logo plus unrelated knobs.
juce::Path buildYinComma(float r) {
    juce::Path light;
    light.addCentredArc(0.0f, 0.0f, r, r, 0.0f, 0.0f, juce::MathConstants<float>::pi, true);
    light.addCentredArc(0.0f, -r * 0.5f, r * 0.5f, r * 0.5f, 0.0f,
                        juce::MathConstants<float>::pi, 0.0f, false);
    light.addCentredArc(0.0f, r * 0.5f, r * 0.5f, r * 0.5f, 0.0f,
                        juce::MathConstants<float>::pi, juce::MathConstants<float>::twoPi, false);
    light.closeSubPath();
    return light;
}

// Central taiji emblem, drawn purely with paths. yinLevel/yangLevel gently
// brighten each eye so the glyph visibly answers to the live macro values,
// not just a static rotation snapshot.
void drawTaiji(juce::Graphics& g, juce::Rectangle<float> area, float rotation,
               const YinYengPalette& palette, float yinLevel = 0.0f, float yangLevel = 0.0f) {
    const auto side = juce::jmin(area.getWidth(), area.getHeight());
    if (side < 6.0f)
        return;
    const auto circle = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const auto r = side * 0.5f;
    const auto centre = circle.getCentre();

    const auto light = buildYinComma(r);
    const auto transform = juce::AffineTransform::rotation(rotation).translated(centre.x, centre.y);

    g.setColour(palette.yangTint.withAlpha(0.9f));
    g.fillEllipse(circle);
    g.setColour(palette.yinTint.withAlpha(0.92f));
    g.fillPath(light, transform);

    const auto yin01 = juce::jlimit(0.0f, 1.0f, yinLevel);
    const auto yang01 = juce::jlimit(0.0f, 1.0f, yangLevel);
    const auto eyeYang = r * (0.17f + 0.05f * yang01);
    const auto eyeYin = r * (0.17f + 0.05f * yin01);
    const auto upper = juce::Point<float>(0.0f, -r * 0.5f).transformedBy(transform);
    const auto lower = juce::Point<float>(0.0f, r * 0.5f).transformedBy(transform);
    g.setColour(palette.yangTint.withAlpha(juce::jmin(1.0f, 0.95f + 0.05f * yang01)));
    g.fillEllipse(juce::Rectangle<float>(eyeYang * 2.0f, eyeYang * 2.0f).withCentre(upper));
    g.setColour(palette.yinTint.withAlpha(juce::jmin(1.0f, 0.95f + 0.05f * yin01)));
    g.fillEllipse(juce::Rectangle<float>(eyeYin * 2.0f, eyeYin * 2.0f).withCentre(lower));

    g.setColour(palette.hairline);
    g.drawEllipse(circle, 1.0f);
}

// A very large, low-contrast taiji field sits behind the controls.  It is
// deliberately stretched in the horizontal direction inside this helper:
// the two macro faces become the two opposing poles of one continuous mark,
// instead of two generic knobs with a logo placed between them.
void drawTaijiField(juce::Graphics& g, juce::Rectangle<float> area, float rotation,
                    const YinYengPalette& palette, float yinLevel, float yangLevel) {
    const auto side = juce::jmin(area.getWidth(), area.getHeight());
    if (side < 12.0f)
        return;

    const auto circle = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const auto r = side * 0.5f;
    const auto centre = circle.getCentre();
    const auto light = buildYinComma(r);
    const auto transform = juce::AffineTransform::rotation(rotation).translated(centre.x, centre.y);
    const auto yin01 = juce::jlimit(0.0f, 1.0f, yinLevel);
    const auto yang01 = juce::jlimit(0.0f, 1.0f, yangLevel);
    const auto horizontalStretch = juce::jmax(1.0f, area.getWidth() / side);

    // A taiji is circular in its native form. A restrained horizontal stretch
    // turns it into a wide field that can sit behind both macro controls while
    // preserving the recognisable comma and eye geometry.
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::scale(horizontalStretch, 1.0f,
                                                 centre.x, centre.y));

    // Ink and paper are intentionally just above the backdrop: at a glance
    // the eye reads the S-curve, while the controls remain the visual focus.
    g.setColour(palette.yangPaper.withAlpha(0.045f + 0.02f * yang01));
    g.fillEllipse(circle);
    g.setColour(palette.ink.withAlpha(0.12f + 0.025f * yin01));
    g.fillPath(light, transform);

    // The eyes are the only brighter marks in this watermark. Their opposing
    // colours mirror the two macro accents and make the logo legible even when
    // the macro controls are at zero.
    const auto eyeRadius = r * 0.075f;
    const auto upper = juce::Point<float>(0.0f, -r * 0.5f).transformedBy(transform);
    const auto lower = juce::Point<float>(0.0f, r * 0.5f).transformedBy(transform);
    g.setColour(palette.yangTint.withAlpha(0.14f + 0.06f * yang01));
    g.fillEllipse(juce::Rectangle<float>(eyeRadius * 2.0f, eyeRadius * 2.0f).withCentre(upper));
    g.setColour(palette.yinTint.withAlpha(0.14f + 0.06f * yin01));
    g.fillEllipse(juce::Rectangle<float>(eyeRadius * 2.0f, eyeRadius * 2.0f).withCentre(lower));

}


const juce::Identifier& displayPosId() {
    static const juce::Identifier id { "yyDisplayPos" };
    return id;
}

// Hardware material helpers. One fixed light source (top-left) and low
// contrast throughout: the brief is a quiet studio rack, not vintage chrome.
namespace material {
constexpr float bevelLight = 0.10f;
constexpr float bevelShade = 0.30f;

void castShadow(juce::Graphics& g, const juce::Path& shape, float blur, juce::Point<float> offset, float alpha) {
    juce::DropShadow(juce::Colours::black.withAlpha(alpha), juce::jmax(1, juce::roundToInt(blur)),
                     offset.roundToInt()).drawForPath(g, shape);
}

// Lit along the top edge, shaded along the bottom, neutral at the sides.
juce::ColourGradient bevelGradient(juce::Rectangle<float> r, float light, float shade) {
    juce::ColourGradient bevel(juce::Colours::white.withAlpha(light), r.getX(), r.getY(),
                               juce::Colours::black.withAlpha(shade), r.getX(), r.getBottom(), false);
    bevel.addColour(0.35, juce::Colours::transparentWhite);
    bevel.addColour(0.65, juce::Colours::transparentBlack);
    return bevel;
}

// Raised plate: soft cast shadow, vertical body gradient, bevelled edge.
void raised(juce::Graphics& g, const juce::Path& shape, juce::Colour top, juce::Colour bottom,
            juce::Colour edge, float elevation) {
    const auto r = shape.getBounds();
    if (elevation > 0.0f)
        castShadow(g, shape, elevation * 2.4f, { 0.0f, elevation * 0.9f }, 0.40f);
    g.setGradientFill(juce::ColourGradient(top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
    g.fillPath(shape);
    g.setColour(edge);
    g.strokePath(shape, juce::PathStrokeType(1.0f));
    g.setGradientFill(bevelGradient(r, bevelLight, bevelShade));
    g.strokePath(shape, juce::PathStrokeType(1.0f),
                 juce::AffineTransform::scale((r.getWidth() - 2.0f) / juce::jmax(1.0f, r.getWidth()),
                                              (r.getHeight() - 2.0f) / juce::jmax(1.0f, r.getHeight()),
                                              r.getCentreX(), r.getCentreY()));
}

void raised(juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour top, juce::Colour bottom,
            juce::Colour edge, float elevation) {
    juce::Path shape;
    shape.addRoundedRectangle(r, corner);
    raised(g, shape, top, bottom, edge, elevation);
}

// Recessed well: darker floor, inner shadow falling from the top-left edge
// and a faint lit lip along the bottom.
void recessed(juce::Graphics& g, const juce::Path& shape, juce::Colour floor) {
    const auto r = shape.getBounds();
    g.setColour(floor);
    g.fillPath(shape);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(shape);
        const auto depth = juce::jmin(7.0f, r.getHeight() * 0.45f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.45f), 0.0f, r.getY(),
                                               juce::Colours::transparentBlack, 0.0f, r.getY() + depth, false));
        g.fillRect(r);
        const auto side = juce::jmin(4.0f, r.getWidth() * 0.3f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.22f), r.getX(), 0.0f,
                                               juce::Colours::transparentBlack, r.getX() + side, 0.0f, false));
        g.fillRect(r);
    }
    juce::ColourGradient lip(juce::Colours::black.withAlpha(0.35f), 0.0f, r.getY(),
                             juce::Colours::white.withAlpha(0.08f), 0.0f, r.getBottom(), false);
    lip.addColour(0.4, juce::Colours::transparentBlack);
    lip.addColour(0.7, juce::Colours::transparentWhite);
    g.setGradientFill(lip);
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void recessed(juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour floor) {
    juce::Path shape;
    shape.addRoundedRectangle(r, corner);
    recessed(g, shape, floor);
}

// Panel screw: domed head, fixed slot angle, lit rim.
void screw(juce::Graphics& g, juce::Point<float> c, float r, const YinYengPalette& palette, float slotAngle) {
    const auto head = juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(c);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillEllipse(head.expanded(1.0f).translated(0.0f, 0.6f));
    g.setGradientFill(juce::ColourGradient(palette.muted.brighter(0.25f), head.getX(), head.getY(),
                                           palette.slate.darker(0.35f), head.getRight(), head.getBottom(), false));
    g.fillEllipse(head);
    const auto d = juce::Point<float>(std::cos(slotAngle), std::sin(slotAngle)) * (r * 0.72f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawLine({ c - d, c + d }, juce::jmax(1.0f, r * 0.30f));
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.drawEllipse(head.reduced(0.5f), 0.8f);
}

// Indicator LED with a dark bezel, a soft glow when lit and a specular dot.
void led(juce::Graphics& g, juce::Rectangle<float> lamp, juce::Colour colour, bool lit, juce::Colour offColour) {
    g.setColour(juce::Colours::black.withAlpha(0.50f));
    g.fillEllipse(lamp.expanded(1.5f));
    if (lit) {
        const auto c = lamp.getCentre();
        juce::ColourGradient glow(colour.withAlpha(0.45f), c.x, c.y, colour.withAlpha(0.0f),
                                  c.x + lamp.getWidth() * 1.1f, c.y, true);
        g.setGradientFill(glow);
        g.fillEllipse(lamp.expanded(lamp.getWidth() * 1.1f));
        g.setGradientFill(juce::ColourGradient(colour.brighter(0.6f), c.x - lamp.getWidth() * 0.2f,
                                               c.y - lamp.getHeight() * 0.2f, colour,
                                               lamp.getRight(), lamp.getBottom(), true));
    } else {
        g.setGradientFill(juce::ColourGradient(offColour.brighter(0.12f), lamp.getX(), lamp.getY(),
                                               offColour.darker(0.5f), lamp.getRight(), lamp.getBottom(), false));
    }
    g.fillEllipse(lamp);
    g.setColour(juce::Colours::white.withAlpha(lit ? 0.55f : 0.12f));
    g.fillEllipse(juce::Rectangle<float>(lamp.getWidth() * 0.36f, lamp.getHeight() * 0.36f)
                      .withCentre(lamp.getCentre() - juce::Point<float>(lamp.getWidth() * 0.17f,
                                                                        lamp.getHeight() * 0.17f)));
}
} // namespace material

} // namespace

//==============================================================================
YinYengLookAndFeel::YinYengLookAndFeel() {
    applyPalette();
}

void YinYengLookAndFeel::setSkin(Skin requestedSkin) {
    if (skin == requestedSkin)
        return;
    skin = requestedSkin;
    knobBodyCache.clear();
    applyPalette();
}

void YinYengLookAndFeel::applyPalette() {
    palette = paletteFor(skin);
    setColour(juce::ResizableWindow::backgroundColourId, palette.ink);
    setColour(juce::Label::textColourId, palette.porcelain);
    setColour(juce::Slider::textBoxTextColourId, palette.porcelain);
    setColour(juce::Slider::textBoxHighlightColourId, palette.yinTint.withAlpha(0.35f));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ComboBox::textColourId, palette.porcelain);
    setColour(juce::ComboBox::backgroundColourId, palette.slate);
    setColour(juce::ComboBox::outlineColourId, palette.hairline);
    setColour(juce::ComboBox::arrowColourId, palette.muted);
    setColour(juce::PopupMenu::backgroundColourId, palette.slate);
    setColour(juce::PopupMenu::textColourId, palette.porcelain);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, palette.yinTint.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::PopupMenu::headerTextColourId, palette.muted);
    setColour(juce::TooltipWindow::backgroundColourId, palette.slate);
    setColour(juce::TooltipWindow::textColourId, palette.porcelain);
    setColour(juce::TooltipWindow::outlineColourId, palette.hairline);
    setColour(juce::ToggleButton::textColourId, palette.porcelain);
    setColour(juce::TextButton::textColourOffId, palette.porcelain);
    setColour(juce::TextButton::textColourOnId, palette.porcelain);
}

void YinYengLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle,
                                          juce::Slider& slider) {
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto side = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto dial = juce::Rectangle<float>(side, side).withCentre(bounds.getCentre()).reduced(side * 0.04f);
    const auto centre = dial.getCentre();
    const auto radius = dial.getWidth() * 0.5f;
    const auto role = roleOf(slider);
    const auto tint = roleTint(role, palette);
    // The editor eases the drawn position toward the parameter value; the
    // parameter itself is never smoothed, so automation and renders are exact.
    const auto shown = slider.getProperties().getWithDefault(displayPosId(), sliderPos);
    const auto pos = juce::jlimit(0.0f, 1.0f, static_cast<float>(static_cast<double>(shown)));
    const auto angle = startAngle + pos * (endAngle - startAngle);
    const auto dimmed = !slider.isEnabled();
    if (dimmed)
        g.beginTransparencyLayer(0.5f);

    if (skin == Skin::trigram && role != macroNone) {
        // The trigram ticks live outside the dial radius; shrinking the whole
        // dial keeps the 3/9-o'clock glyphs inside the slider bounds.
        const auto discRadius = radius * 0.86f * 0.803f;
        juce::Path disc;
        disc.addEllipse(juce::Rectangle<float>(discRadius * 2.0f, discRadius * 2.0f).withCentre(centre));
        material::castShadow(g, disc, radius * 0.12f, { radius * 0.02f, radius * 0.06f }, 0.50f);
        drawTrigramDial(g, centre, radius * 0.86f, pos, startAngle, endAngle,
                        role, palette, slider.hasKeyboardFocus(false));
        g.setGradientFill(material::bevelGradient(disc.getBounds(), 0.20f, 0.35f));
        g.strokePath(disc, juce::PathStrokeType(1.2f));
        if (dimmed)
            g.endTransparencyLayer();
        return;
    }

    const auto macro = role != macroNone;
    const auto trackWidth = juce::jmax(2.5f, radius * (macro ? 0.06f : 0.085f));
    const auto trackRadius = radius - trackWidth * 0.5f - 1.0f;
    const auto skirtRadius = radius * (macro ? 0.74f : 0.70f);
    const auto capRadius = skirtRadius * 0.80f;

    // Printed scale on the faceplate: track, value arc and harmonic ticks.
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(role == macroYang ? palette.yangTrack : palette.yinTrack);
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (pos > 0.0005f) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
        if (macro) {
            g.setColour(tint.withAlpha(0.16f));
            g.strokePath(value, juce::PathStrokeType(trackWidth * 2.4f, juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }
        g.setColour(tint);
        g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    if (macro) {
        const auto ticks = 16;
        const auto inner = trackRadius - trackWidth - 2.0f;
        for (int i = 0; i <= ticks; ++i) {
            const auto proportion = static_cast<float>(i) / static_cast<float>(ticks);
            const auto tickAngle = startAngle + proportion * (endAngle - startAngle);
            const auto emphasised = (role == macroYin) ? (i % 2 == 1) : (i % 2 == 0);
            const auto outer = juce::jmax(skirtRadius + 3.0f, inner - (emphasised ? radius * 0.07f : radius * 0.04f));
            const juce::Point<float> direction(std::sin(tickAngle), -std::cos(tickAngle));
            const auto lit = proportion <= pos + 1.0e-4f;
            g.setColour(emphasised ? tint.withAlpha(lit ? 0.95f : 0.34f)
                                   : palette.porcelain.withAlpha(lit ? 0.45f : 0.16f));
            g.drawLine({ centre + direction * inner, centre + direction * outer }, emphasised ? 1.6f : 1.0f);
        }
    }

    // Static knob body (shadow, skirt, cap, bevels) from the image cache. Its
    // lighting never rotates, exactly like a real knob under a fixed lamp.
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto pad = radius * 0.25f;
    g.setOpacity(1.0f); // drawImage inherits the last colour's alpha
    // Blit 1:1 in device pixels on an integer device offset, which keeps the
    // renderer on its fast untransformed path (a fractional scale resamples).
    const auto deviceX = std::round((centre.x - (radius + pad)) * scale) / scale;
    const auto deviceY = std::round((centre.y - (radius + pad)) * scale) / scale;
    g.drawImageTransformed(knobBody(role, radius, scale),
                           juce::AffineTransform::scale(1.0f / scale).translated(deviceX, deviceY));

    // Knurled skirt: the grooves turn with the knob, their sheen does not.
    // Grooves are batched into a few paths (sheen quantised into buckets) so
    // an animating knob strokes five paths instead of ~100 lines.
    {
        const auto grooves = macro ? 48 : 28;
        const auto rA = capRadius + (skirtRadius - capRadius) * 0.30f;
        const auto rB = skirtRadius - 1.2f;
        const auto lightAngle = -juce::MathConstants<float>::pi * 0.25f;
        constexpr int buckets = 4;
        juce::Path dark;
        std::array<juce::Path, buckets> sheen;
        for (int i = 0; i < grooves; ++i) {
            const auto a = angle + static_cast<float>(i) * juce::MathConstants<float>::twoPi / static_cast<float>(grooves);
            const juce::Point<float> direction(std::sin(a), -std::cos(a));
            dark.addLineSegment({ centre + direction * rA, centre + direction * rB }, 1.0f);
            const auto b = a + juce::MathConstants<float>::pi / static_cast<float>(grooves);
            const juce::Point<float> lit(std::sin(b), -std::cos(b));
            const auto facing = juce::jmax(0.0f, std::cos(b - lightAngle));
            const auto bucket = juce::jlimit(0, buckets - 1, static_cast<int>(facing * buckets));
            sheen[static_cast<std::size_t>(bucket)].addLineSegment({ centre + lit * rA, centre + lit * rB }, 0.8f);
        }
        g.setColour(juce::Colours::black.withAlpha(0.30f));
        g.fillPath(dark);
        for (int k = 0; k < buckets; ++k) {
            g.setColour(juce::Colours::white.withAlpha(0.03f + 0.09f * (static_cast<float>(k) + 0.5f) / buckets));
            g.fillPath(sheen[static_cast<std::size_t>(k)]);
        }
    }

    // Taiji-fragment wash printed on the cap. Yin keeps the comma at rest;
    // Yang carries the half-turn counterpart. It brightens with the value.
    if (macro) {
        const auto comma = buildYinComma(capRadius * 0.92f);
        const auto rotation = (role == macroYang) ? juce::MathConstants<float>::pi : 0.0f;
        g.setColour(tint.withAlpha(0.07f + 0.20f * pos));
        g.fillPath(comma, juce::AffineTransform::rotation(rotation).translated(centre));
    }

    // Indicator line with its own small shadow, plus a tinted pip on the
    // skirt for the macros.
    const auto indicatorWidth = juce::jmax(macro ? 2.5f : 1.8f, radius * (macro ? 0.032f : 0.06f));
    juce::Path indicator;
    indicator.addRoundedRectangle(-indicatorWidth * 0.5f, -capRadius * 0.90f, indicatorWidth,
                                  capRadius * 0.62f, indicatorWidth * 0.5f);
    const auto turn = juce::AffineTransform::rotation(angle).translated(centre);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillPath(indicator, turn.translated(0.5f, 1.0f));
    g.setColour(role == macroYang ? palette.ink : palette.porcelain);
    g.fillPath(indicator, turn);
    if (macro) {
        const auto pipRadius = juce::jmax(1.5f, (skirtRadius - capRadius) * 0.26f);
        const auto pip = centre + juce::Point<float>(std::sin(angle), -std::cos(angle))
                                      * ((skirtRadius + capRadius) * 0.5f);
        material::led(g, juce::Rectangle<float>(pipRadius * 2.0f, pipRadius * 2.0f).withCentre(pip),
                      tint, true, palette.toggleLampOff);
    }

    if (slider.hasKeyboardFocus(false)) {
        g.setColour(tint.withAlpha(0.55f));
        g.drawEllipse(dial.reduced(0.5f), 1.4f);
    }
    if (dimmed)
        g.endTransparencyLayer();
}

juce::Image YinYengLookAndFeel::knobBody(int role, float radius, float scale) {
    const auto key = juce::String(role) + ":" + juce::String(juce::roundToInt(radius * 4.0f)) + ":"
                   + juce::String(juce::roundToInt(scale * 100.0f));
    if (auto found = knobBodyCache.find(key); found != knobBodyCache.end())
        return found->second;
    if (knobBodyCache.size() > 48)
        knobBodyCache.clear();

    const auto macro = role != macroNone;
    const auto pad = radius * 0.25f;
    const auto extent = (radius + pad) * 2.0f;
    const auto pixels = juce::jmax(1, juce::roundToInt(std::ceil(extent * scale)));
    juce::Image image(juce::Image::ARGB, pixels, pixels, true);
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(scale));
    const juce::Point<float> centre(radius + pad, radius + pad);
    const auto skirtRadius = radius * (macro ? 0.74f : 0.70f);
    const auto capRadius = skirtRadius * 0.80f;

    juce::Colour skirtLight, skirtDark, capLight, capBase;
    if (role == macroYang) {
        skirtLight = palette.yangPaper.darker(0.20f);
        skirtDark = palette.yangPaper.darker(0.85f);
        capLight = palette.yangPaper.brighter(0.25f);
        capBase = palette.yangPaper.darker(0.10f);
    } else if (role == macroYin) {
        skirtLight = palette.slate.brighter(0.30f);
        skirtDark = palette.ink.darker(0.50f);
        // Keep yin dark, but give the cap enough separation from the module
        // to read at the same distance as the porcelain yang cap.
        capLight = palette.slate.brighter(0.38f);
        capBase = palette.ink.interpolatedWith(palette.slate, 0.32f);
    } else {
        skirtLight = palette.slate.brighter(0.40f);
        skirtDark = palette.ink.darker(0.40f);
        capLight = palette.slate.brighter(0.45f);
        capBase = palette.slate.brighter(0.08f);
    }

    const auto skirtCircle = juce::Rectangle<float>(skirtRadius * 2.0f, skirtRadius * 2.0f).withCentre(centre);
    juce::Path skirt;
    skirt.addEllipse(skirtCircle);
    material::castShadow(g, skirt, radius * 0.16f, { radius * 0.03f, radius * 0.08f }, 0.55f);
    g.setGradientFill(juce::ColourGradient(skirtLight, centre.x - skirtRadius * 0.7f, centre.y - skirtRadius * 0.7f,
                                           skirtDark, centre.x + skirtRadius * 0.7f, centre.y + skirtRadius * 0.7f,
                                           false));
    g.fillPath(skirt);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.strokePath(skirt, juce::PathStrokeType(1.0f));
    g.setGradientFill(material::bevelGradient(skirtCircle, 0.18f, 0.35f));
    g.drawEllipse(skirtCircle.reduced(1.0f), 1.0f);

    // The cap stands proud of the skirt: a contact shadow, then a machined
    // face lit from the top-left with faint concentric turning marks.
    const auto capCircle = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(capCircle.expanded(radius * 0.015f).translated(0.0f, radius * 0.02f));
    g.setGradientFill(juce::ColourGradient(capLight, centre.x - capRadius * 0.35f, centre.y - capRadius * 0.45f,
                                           capBase, centre.x + capRadius * 0.6f, centre.y + capRadius * 0.75f, true));
    g.fillEllipse(capCircle);
    for (int ring = 1; ring <= 4; ++ring) {
        g.setColour(ring % 2 == 0 ? juce::Colours::white.withAlpha(0.025f) : juce::Colours::black.withAlpha(0.03f));
        g.drawEllipse(capCircle.reduced(capRadius * 0.17f * static_cast<float>(ring)), 0.8f);
    }
    g.setGradientFill(material::bevelGradient(capCircle, 0.24f, 0.32f));
    g.drawEllipse(capCircle.reduced(0.5f), 1.0f);
    if (role == macroYin) {
        g.setColour(palette.porcelain.withAlpha(0.24f));
        g.drawEllipse(capCircle.reduced(1.0f), 1.0f);
    }

    knobBodyCache[key] = image;
    return image;
}

void YinYengLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool down) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.5f);
    const auto on = button.getToggleState();
    const auto pressed = on || down;
    const auto accent = button.getComponentID() == "bypass" ? palette.yangTint : palette.yinTint;
    const auto corner = juce::jmin(6.0f, bounds.getHeight() * 0.3f);

    // Push-button: raised when off, seated into the panel when engaged.
    if (pressed) {
        material::recessed(g, bounds, corner, palette.ink.interpolatedWith(palette.slate, 0.35f));
        if (on) {
            g.setColour(accent.withAlpha(0.07f));
            g.fillRoundedRectangle(bounds, corner);
        }
    } else {
        material::raised(g, bounds, corner, palette.slate.brighter(highlighted ? 0.16f : 0.09f),
                         palette.slate.darker(0.28f), juce::Colours::black.withAlpha(0.45f), 1.0f);
    }

    const auto lampSize = bounds.getHeight() * 0.34f;
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize)
                          .withCentre({ bounds.getX() + bounds.getHeight() * 0.5f, bounds.getCentreY() });
    material::led(g, lamp, accent, on, palette.toggleLampOff);

    const auto textArea = bounds.withTrimmedLeft(bounds.getHeight()).reduced(2.0f, 0.0f)
                              .translated(0.0f, pressed ? 0.5f : 0.0f);
    g.setColour(on ? palette.porcelain : palette.muted.brighter(highlighted ? 0.3f : 0.0f));
    g.setFont(captionFont(typescale::label, true).withExtraKerningFactor(0.04f));
    g.drawFittedText(button.getButtonText(), textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void YinYengLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool highlighted, bool down) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.5f);
    const auto corner = juce::jmin(6.0f, bounds.getHeight() * 0.3f);
    if (down)
        material::recessed(g, bounds, corner, palette.ink.interpolatedWith(palette.slate, 0.35f));
    else
        material::raised(g, bounds, corner, palette.slate.brighter(highlighted ? 0.18f : 0.10f),
                         palette.slate.darker(0.28f), juce::Colours::black.withAlpha(0.45f), 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.yinTint.withAlpha(0.55f));
        g.drawRoundedRectangle(bounds, corner, 1.2f);
    }
}

juce::Font YinYengLookAndFeel::getTextButtonFont(juce::TextButton&, int) {
    return captionFont(typescale::label, true).withExtraKerningFactor(0.06f);
}

void YinYengLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box) {
    // Selector window: a recessed display set into the panel.
    const auto bounds = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(1.0f);
    const auto corner = juce::jmin(6.0f, bounds.getHeight() * 0.3f);
    material::recessed(g, bounds, corner, palette.ink.darker(0.25f));
    if (box.hasKeyboardFocus(false)) {
        g.setColour(palette.yinTint.withAlpha(0.55f));
        g.drawRoundedRectangle(bounds, corner, 1.2f);
    }

    juce::Path arrow;
    const auto cx = bounds.getRight() - 15.0f;
    const auto cy = bounds.getCentreY();
    arrow.startNewSubPath(cx - 4.5f, cy - 2.2f);
    arrow.lineTo(cx, cy + 2.8f);
    arrow.lineTo(cx + 4.5f, cy - 2.2f);
    g.setColour(palette.muted);
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
}

void YinYengLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(10, 0, box.getWidth() - 30, box.getHeight());
    label.setFont(captionFont(typescale::body));
    label.setJustificationType(juce::Justification::centredLeft);
}

juce::Label* YinYengLookAndFeel::createSliderTextBox(juce::Slider& slider) {
    const auto& palette = this->palette;
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    // Borderless, flush value readout: the white outline of the default text box
    // fights with the engraved dial styling.
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineWhenEditingColourId, roleTint(roleOf(slider), palette).withAlpha(0.7f));
    label->setColour(juce::Label::backgroundWhenEditingColourId, palette.ink.brighter(0.04f));
    label->setColour(juce::Label::textWhenEditingColourId, palette.porcelain);
    label->setJustificationType(juce::Justification::centred);
    const auto role = roleOf(slider);
    label->setFont(captionFont(role == macroNone ? typescale::label : typescale::value, role != macroNone));
    if (role != macroNone)
        label->setColour(juce::Label::textColourId, roleTint(role, palette));
    return label;
}

juce::Font YinYengLookAndFeel::getLabelFont(juce::Label& label) {
    // Honour explicitly assigned fonts (value readouts) and only enforce a floor.
    auto font = label.getFont();
    if (font.getHeight() < 9.0f)
        font.setHeight(9.0f);
    return font;
}

juce::Font YinYengLookAndFeel::captionFont(float size, bool bold) const {
    if (skin == Skin::trigram)
        return juce::Font(juce::FontOptions("Optima", size * 1.12f,
                                            bold ? juce::Font::bold : juce::Font::plain));
    return uiFont(size, bold);
}

juce::Font YinYengLookAndFeel::titleFont(float size, bool bold) const {
    if (skin == Skin::trigram)
        return juce::Font(juce::FontOptions("Didot", size,
                                            bold ? juce::Font::bold : juce::Font::plain));
    return uiFont(size, bold);
}

//==============================================================================
YinYengMeter::YinYengMeter(bool isOutput) : output(isOutput) {
    setInterceptsMouseClicks(false, false);
}

void YinYengMeter::setLevel(float linearPeak) noexcept {
    const auto safe = std::isfinite(linearPeak) ? juce::jlimit(0.0f, 4.0f, linearPeak) : 0.0f;
    const auto db = juce::Decibels::gainToDecibels(safe, -60.0f);
    // The clamp admits +12 dB of headroom, so the scale shows it: peaks
    // above the former +6 dB ceiling previously pinned identically at the
    // top and were indistinguishable from real overshoot.
    const auto normalised = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 72.0f);
    level = normalised > level ? normalised : level * 0.82f + normalised * 0.18f;
    hold = normalised > hold ? normalised : juce::jmax(normalised, hold - 0.012f);
    repaint();
}

void YinYengMeter::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    const auto* yy = dynamic_cast<const YinYengLookAndFeel*>(&getLookAndFeel());
    if (yy == nullptr) {
        g.fillAll(juce::Colours::black);
        return;
    }
    const auto& palette = yy->getPalette();
    const auto accent = output ? palette.yangTint : palette.yinTint;
    const auto corner = juce::jmin(6.0f, bounds.getWidth() * 0.3f);
    material::recessed(g, bounds, corner, palette.ink.darker(0.55f));

    const auto inner = bounds.reduced(5.0f, 6.0f);
    if (yy->getSkin() == YinYengLookAndFeel::Skin::trigram) {
        // Yao segments: a solid stroke per lit cell, a broken pair when off.
        const int cells = 30;
        const auto row = inner.getHeight() / cells;
        const auto bar = row * 0.30f;
        const auto gap = inner.getWidth() * 0.075f;
        for (int i = 0; i < cells; ++i) {
            const auto y = inner.getBottom() - (i + 1) * row + (row - bar) * 0.5f;
            if (static_cast<float>(i) / cells < level) {
                g.setColour(palette.porcelain);
                g.fillRect(inner.getX(), y, inner.getWidth(), bar);
            } else {
                g.setColour(palette.yinTrack);
                g.fillRect(inner.getX(), y, inner.getWidth() * 0.5f - gap, bar);
                g.fillRect(inner.getX() + inner.getWidth() * 0.5f + gap, y,
                           inner.getWidth() * 0.5f - gap, bar);
            }
        }
        if (hold > 0.01f) {
            const auto y = inner.getBottom() - inner.getHeight() * hold;
            g.setColour(palette.porcelain.withAlpha(0.85f));
            g.fillRect(juce::Rectangle<float>(inner.getX(), y - 1.0f, inner.getWidth(), 2.0f));
        }
        return;
    }

    // LED ladder: unlit segments stay faintly visible behind the glass. The
    // scale spans -60..+12 dB, so 0 dB sits at 60/72 of the height.
    constexpr float segment = 3.0f;
    constexpr float step = 5.0f;
    const auto cells = juce::jmax(1, static_cast<int>((inner.getHeight() + (step - segment)) / step));
    const auto holdCell = hold > 0.01f ? juce::jlimit(0, cells - 1, static_cast<int>(hold * cells)) : -1;
    for (int i = 0; i < cells; ++i) {
        const auto proportion = (static_cast<float>(i) + 0.5f) / static_cast<float>(cells);
        const auto colour = proportion < 0.70f ? accent
                          : proportion < 60.0f / 72.0f ? juce::Colour(0xffffc857)
                                                        : juce::Colour(0xffff5a4f);
        const auto lit = proportion <= level;
        const auto alpha = lit ? 0.95f : (i == holdCell ? 0.85f : 0.08f);
        const auto y = inner.getBottom() - static_cast<float>(i) * step - segment;
        g.setColour(colour.withAlpha(alpha));
        g.fillRoundedRectangle(juce::Rectangle<float>(inner.getX(), y, inner.getWidth(), segment), 1.0f);
    }
    juce::ColourGradient glass(juce::Colours::white.withAlpha(0.05f), bounds.getX(), 0.0f,
                               juce::Colours::transparentWhite, bounds.getCentreX(), 0.0f, false);
    g.setGradientFill(glass);
    g.fillRoundedRectangle(bounds.reduced(1.0f), corner);
}

//==============================================================================
YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p) {
    setLookAndFeel(&lookAndFeel);
    tooltipWindow = std::make_unique<juce::TooltipWindow>(this, 520);

    configureRotary(yinMacro, "yinMacro", "Yin macro, odd harmonic drive",
                    "YIN - odd harmonic series (3rd, 5th, 7th...). Adds hollow, woody weight and "
                    "presence that keeps a vocal or snare forward without extra level.",
                    YinYengLookAndFeel::macroYin);
    configureRotary(yangMacro, "yangMacro", "Yang macro, even harmonic drive",
                    "YANG - even harmonic series (2nd, 4th, 6th...). Adds warm, round body and "
                    "sheen that thickens kicks, bass and toms.",
                    YinYengLookAndFeel::macroYang);
    // Knob feel only: centre travel lands near the measured even/odd
    // crossover (~0.73 effective) instead of ~0.27. The parameter stays
    // linear, so presets, automation and renders are bit-identical.
    yangMacro.setSkewFactorFromMidPoint(0.73);
    configureRotary(inputTrim, "input", "Input trim in decibels",
                    "Drive into the harmonic stage. Higher input means more saturation.",
                    YinYengLookAndFeel::macroNone);
    configureRotary(mix, "mix", "Dry wet mix",
                    "Parallel blend between the dry signal and the harmonically enhanced signal.",
                    YinYengLookAndFeel::macroNone);
    configureRotary(outputTrim, "output", "Output trim in decibels",
                    "Final output trim applied after auto gain compensation.",
                    YinYengLookAndFeel::macroNone);

    // Suffixes are supplied by the custom text formatters below.
    for (auto* anySlider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim })
        anySlider->setTextValueSuffix("");

    quality.setComponentID("quality");
    quality.setTitle("Processing quality");
    quality.setTooltip("High is the default and uses the most CPU; Eco and Normal trade alias headroom for lower CPU.");
    quality.addItemList({ "ECO", "NORMAL", "HIGH" }, 1);
    quality.setWantsKeyboardFocus(true);
    addAndMakeVisible(quality);

    presetBrowser.setComponentID("presetBrowser");
    presetBrowser.setTitle("Preset browser");
    presetBrowser.setTooltip("Factory presets grouped by source, plus your saved user presets under USER.");
    presetBrowser.setWantsKeyboardFocus(true);
    addAndMakeVisible(presetBrowser);
    buildPresetBrowser();

    savePreset.setComponentID("savePreset");
    savePreset.setTitle("Save user preset");
    savePreset.setTooltip("Store the current settings as a user preset. Saved presets appear under USER and travel with the session.");
    savePreset.setWantsKeyboardFocus(true);
    addAndMakeVisible(savePreset);

    skinSelector.setComponentID("skinSelector");
    skinSelector.setTitle("UI skin");
    skinSelector.setTooltip("Choose the editor colour treatment. This changes appearance only, not the sound.");
    skinSelector.setWantsKeyboardFocus(true);
    addAndMakeVisible(skinSelector);
    buildSkinSelector();

    autoGain.setComponentID("autoGain");
    autoGain.setTitle("Auto gain compensation");
    autoGain.setTooltip("Level-matches the processed signal to the input so louder never sounds better by accident.");
    autoGain.setWantsKeyboardFocus(true);
    addAndMakeVisible(autoGain);

    analogFinish.setComponentID("analogFinish");
    analogFinish.setTitle("Analog finish");
    analogFinish.setTooltip("Adds a level-tracked high-frequency softening and a quiet analog-style noise floor. Digital silence stays exactly silent.");
    analogFinish.setWantsKeyboardFocus(true);
    addAndMakeVisible(analogFinish);

    bypass.setComponentID("bypass");
    bypass.setTitle("Bypass");
    bypass.setTooltip("Latency-aligned soft bypass for click-free A/B comparison.");
    bypass.setWantsKeyboardFocus(true);
    addAndMakeVisible(bypass);

    linkKnob.setComponentID("link");
    linkKnob.setTitle("Link");
    linkKnob.setTooltip("Yin drives both macros; the stored Yang value returns when unlinked.");
    linkKnob.setWantsKeyboardFocus(true);
    addAndMakeVisible(linkKnob);

    compensationReadout.setComponentID("compensationReadout");
    compensationReadout.setName("Auto gain compensation readout");
    compensationReadout.setTitle("Auto gain compensation readout");
    compensationReadout.setTooltip("Live gain the level matcher is applying to keep loudness constant.");
    compensationReadout.setJustificationType(juce::Justification::centred);
    compensationReadout.setFont(lookAndFeel.captionFont(typescale::body, true));
    compensationReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().porcelain);
    compensationReadout.setText("MATCH 0.0 dB", juce::dontSendNotification);
    addAndMakeVisible(compensationReadout);

    inputMeter.setComponentID("inputMeter");
    inputMeter.setTitle("Input level meter");
    inputMeter.setName("Input level meter");
    addAndMakeVisible(inputMeter);

    outputMeter.setComponentID("outputMeter");
    outputMeter.setTitle("Output level meter");
    outputMeter.setName("Output level meter");
    addAndMakeVisible(outputMeter);

    auto& state = processor.parameters;
    yinAttachment    = std::make_unique<SliderAttachment>(state, "yin", yinMacro);
    yangAttachment   = std::make_unique<SliderAttachment>(state, "yang", yangMacro);

    // Slider attachments repaint only the slider itself. The taiji emblem lives in
    // the editor's own paint(), between the two macros, so it needs an explicit
    // invalidation whenever a macro value moves (drag, automation or preset load).
    yinMacro.onValueChange  = [this] { repaintEmblem(); };
    yangMacro.onValueChange = [this] { repaintEmblem(); };

    inputAttachment  = std::make_unique<SliderAttachment>(state, "input", inputTrim);
    mixAttachment    = std::make_unique<SliderAttachment>(state, "mix", mix);
    outputAttachment = std::make_unique<SliderAttachment>(state, "output", outputTrim);
    qualityAttachment = std::make_unique<ComboBoxAttachment>(state, "quality", quality);
    autoGainAttachment = std::make_unique<ButtonAttachment>(state, "autoGain", autoGain);
    analogFinishAttachment = std::make_unique<ButtonAttachment>(state, "analogFinish", analogFinish);
    bypassAttachment = std::make_unique<ButtonAttachment>(state, "bypass", bypass);

    linkAttachment = std::make_unique<ButtonAttachment>(state, "link", linkKnob);
    linkKnob.onStateChange = [this] {
        yangMacro.setEnabled(! linkKnob.getToggleState());
    };
    yangMacro.setEnabled(! linkKnob.getToggleState());

    // Commercial-grade readouts: normalised controls read as percentages, trims as
    // signed decibels. Attachments install their own formatters, so override after.
    for (auto* percentSlider : { &yinMacro, &yangMacro, &mix }) {
        percentSlider->textFromValueFunction = [](double value) {
            return juce::String(juce::roundToInt(value * 100.0)) + " %";
        };
        percentSlider->valueFromTextFunction = [](const juce::String& text) {
            return juce::jlimit(0.0, 1.0, text.retainCharacters("0123456789.-").getDoubleValue() / 100.0);
        };
    }
    for (auto* trimSlider : { &inputTrim, &outputTrim }) {
        trimSlider->textFromValueFunction = [](double value) {
            const auto rounded = std::abs(value) < 0.05 ? 0.0 : value;
            return (rounded > 0.0 ? "+" : "") + juce::String(rounded, 1) + " dB";
        };
        trimSlider->valueFromTextFunction = [](const juce::String& text) {
            return juce::jlimit(-24.0, 24.0, text.retainCharacters("0123456789.-+").getDoubleValue());
        };
    }
    yinMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 120, 30);
    yangMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 120, 30);
    for (auto* anySlider : { &yinMacro, &yangMacro, &mix, &inputTrim, &outputTrim })
        anySlider->updateText();

    presetBrowser.onChange = [this] {
        const auto selectedId = presetBrowser.getSelectedId();
        if (selectedId >= userPresetIdBase) {
            const auto userIndex = selectedId - userPresetIdBase;
            if (userIndex < userPresetNames.size()
                && processor.loadUserPreset(userPresetNames[userIndex])) {
                // The browser now follows the user entry, not the stale factory
                // index. It is updated to a sentinel (not left at the previous
                // program) so the refresh timer sees no mismatch and leaves the
                // user selection alone, and so a later factory pick is not
                // skipped as "already selected".
                lastProgram = userPresetSentinel;
            }
            return;
        }
        const auto index = selectedId - 1;
        if (index >= 0 && index < processor.getNumPrograms() && index != lastProgram) {
            lastProgram = index;
            processor.setCurrentProgram(index);
        }
    };
    savePreset.onClick = [this] { promptSaveUserPreset(); };
    skinSelector.onChange = [this] { applySkinFromSelector(); };
    refreshPresetSelection();

    setResizable(true, true);
    setResizeLimits(820, 560, 1180, 760);
    getConstrainer()->setFixedAspectRatio(0.0);
    setSize(980, 640);

    // Knob display easing. Double-click returns to each parameter's own
    // default (it used to return MIX to 0 %).
    juce::Slider* animated[] = { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim };
    const char* parameterIds[] = { "yin", "yang", "input", "mix", "output" };
    for (std::size_t i = 0; i < knobMotion.size(); ++i) {
        knobMotion[i].slider = animated[i];
        if (auto* parameter = processor.parameters.getParameter(parameterIds[i]))
            animated[i]->setDoubleClickReturnValue(true, parameter->convertFrom0to1(parameter->getDefaultValue()));
    }
    syncKnobMotion();
    vblank = std::make_unique<juce::VBlankAttachment>(this, [this](double timestampSec) {
        const auto elapsed = lastVBlankTime > 0.0 ? timestampSec - lastVBlankTime : 1.0 / 60.0;
        lastVBlankTime = timestampSec;
        advanceKnobMotion(elapsed);
    });
    startTimerHz(30);
    // Set the initial tier wording before the first frame, so a 192 kHz host
    // never shows "HIGH" as if it differed from Normal.
    refreshQualityTierLabels();
}

YinYengAudioProcessorEditor::~YinYengAudioProcessorEditor() {
    vblank.reset();
    stopTimer();
    tooltipWindow.reset();
    setLookAndFeel(nullptr);
}

float YinYengAudioProcessorEditor::shownValue(juce::Slider& slider) {
    const auto stored = slider.getProperties()[displayPosId()];
    const auto proportion = stored.isVoid() ? slider.valueToProportionOfLength(slider.getValue())
                                            : static_cast<double>(stored);
    return static_cast<float>(slider.proportionOfLengthToValue(juce::jlimit(0.0, 1.0, proportion)));
}

void YinYengAudioProcessorEditor::syncKnobMotion() {
    for (auto& motion : knobMotion) {
        motion.shown = static_cast<float>(motion.slider->valueToProportionOfLength(motion.slider->getValue()));
        motion.slider->getProperties().set(displayPosId(), motion.shown);
    }
}

bool YinYengAudioProcessorEditor::isKnobMotionActive() const {
    for (const auto& motion : knobMotion)
        if (!juce::exactlyEqual(motion.shown, static_cast<float>(motion.slider->valueToProportionOfLength(motion.slider->getValue()))))
            return true;
    return false;
}

void YinYengAudioProcessorEditor::advanceKnobMotion(double elapsedSeconds) {
    // Exponential approach: a hand on the knob gets a near-instant response,
    // automation, presets, wheel steps and resets glide in. Within the snap
    // window the display lands exactly on the value and stops repainting.
    constexpr double dragTimeConstant = 0.020;
    constexpr double settleTimeConstant = 0.110;
    constexpr float snapWindow = 0.0015f;
    const auto dt = juce::jlimit(1.0 / 240.0, 1.0 / 20.0, elapsedSeconds);
    auto macroMoved = false;
    for (auto& motion : knobMotion) {
        const auto target = static_cast<float>(motion.slider->valueToProportionOfLength(motion.slider->getValue()));
        const auto difference = target - motion.shown;
        if (juce::exactlyEqual(difference, 0.0f))
            continue;
        const auto timeConstant = motion.slider->isMouseButtonDown() ? dragTimeConstant : settleTimeConstant;
        const auto step = static_cast<float>(1.0 - std::exp(-dt / timeConstant));
        motion.shown = std::abs(difference) <= snapWindow ? target : motion.shown + difference * step;
        motion.slider->getProperties().set(displayPosId(), motion.shown);
        motion.slider->repaint();
        macroMoved = macroMoved || motion.slider == &yinMacro || motion.slider == &yangMacro;
    }
    if (macroMoved)
        repaintEmblem();
}

void YinYengAudioProcessorEditor::configureRotary(juce::Slider& slider, const juce::String& componentId,
                                                  const juce::String& title, const juce::String& tooltip,
                                                  int macroRole) {
    slider.setComponentID(componentId);
    slider.setName(title);
    slider.setTitle(title);
    slider.setTooltip(tooltip);
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setRotaryParameters(rotaryStart, rotaryEnd, true);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, 20);
    slider.setWantsKeyboardFocus(true);
    slider.setMouseDragSensitivity(220);
    slider.setVelocityBasedMode(false);
    // Holding Shift swaps to JUCE's velocity mode at low sensitivity, which
    // acts as a fine-adjust drag.
    slider.setVelocityModeParameters(0.35, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    slider.setDoubleClickReturnValue(true, 0.0);
    slider.getProperties().set("macroRole", macroRole);
    addAndMakeVisible(slider);
}

juce::Rectangle<int> YinYengAudioProcessorEditor::emblemRepaintArea() const {
    // The taiji emblem (and the header stamp, which mirrors it) are painted by
    // the editor itself, so no child component invalidates them.
    return emblemBox.expanded(layout::xs);
}

void YinYengAudioProcessorEditor::repaintEmblem() {
    const auto area = emblemRepaintArea();
    if (!area.isEmpty())
        repaint(area);
    repaint(headerArea.withWidth(layout::headerHeight));
}

void YinYengAudioProcessorEditor::buildPresetBrowser() {
    presetBrowser.clear(juce::dontSendNotification);
    const auto presets = yinyeng::presets::all();
    auto lastCategory = static_cast<int>(-1);
    presetItemCount = 0;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto category = static_cast<int>(presets[i].category);
        if (category != lastCategory) {
            lastCategory = category;
            const char* headings[] = { "VOCAL", "DRUM", "BUS", "INSTRUMENT", "CREATIVE" };
            const auto index = juce::jlimit(0, 4, category);
            presetBrowser.addSectionHeading(headings[index]);
        }
        presetBrowser.addItem(processor.getProgramName(static_cast<int>(i)), static_cast<int>(i) + 1);
        ++presetItemCount;
    }

    userPresetNames = processor.listUserPresets();
    if (!userPresetNames.isEmpty()) {
        presetBrowser.addSectionHeading("USER");
        for (int i = 0; i < userPresetNames.size(); ++i)
            presetBrowser.addItem(userPresetNames[i], userPresetIdBase + i);
    }
}

void YinYengAudioProcessorEditor::buildSkinSelector() {
    skinSelector.clear(juce::dontSendNotification);
    skinSelector.addItemList({ "JADE", "CELADON", "VERMILION", "MOONLIGHT", "TRIGRAM" }, 1);
    skinSelector.setSelectedId(static_cast<int>(lookAndFeel.getSkin()) + 1,
                               juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::applySkinFromSelector() {
    const auto selected = juce::jlimit(1, 5, skinSelector.getSelectedId());
    lookAndFeel.setSkin(static_cast<YinYengLookAndFeel::Skin>(selected - 1));
    // A skin is an editor-only preference, so it deliberately does not enter
    // APVTS state or alter the audio processor's parameter contract.
    compensationReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().porcelain);
    for (auto* slider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim }) {
        slider->setTextBoxStyle(slider->getTextBoxPosition(), false,
                                slider->getTextBoxWidth(), slider->getTextBoxHeight());
        slider->updateText();
    }
    staticLayer = {};
    sendLookAndFeelChange();
    repaint();
    for (auto* child : getChildren())
        child->repaint();
}

void YinYengAudioProcessorEditor::refreshPresetSelection() {
    // A user preset owns the browser entry. The factory index still points at
    // whatever was loaded last, so syncing it here would overwrite the user
    // selection on the next timer tick, right after the recall.
    if (lastProgram == userPresetSentinel)
        return;
    const auto program = processor.getCurrentProgram();
    if (program == lastProgram)
        return;
    lastProgram = program;
    if (program >= 0 && program < presetItemCount)
        presetBrowser.setSelectedId(program + 1, juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::promptSaveUserPreset() {
    auto* dialog = new juce::AlertWindow("Save user preset",
                                         "Store the current settings as a user preset.",
                                         juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("presetName", "", "Preset name:");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeEditor = juce::Component::SafePointer<YinYengAudioProcessorEditor>(this),
         safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog)](int result) {
            if (result == 0 || safeEditor == nullptr || safeDialog == nullptr)
                return;
            const auto name = safeDialog->getTextEditorContents("presetName").trim();
            if (name.isEmpty())
                return;
            safeEditor->processor.saveUserPreset(name);
            safeEditor->buildPresetBrowser();
            // The new save becomes the browser's current entry, exactly like the
            // onChange path: park the factory index on the sentinel so the
            // refresh timer does not snap back to the stale factory entry.
            safeEditor->lastProgram = userPresetSentinel;
            const auto userIndex = safeEditor->userPresetNames.indexOf(name);
            if (userIndex >= 0)
                safeEditor->presetBrowser.setSelectedId(userPresetIdBase + userIndex,
                                                        juce::dontSendNotification);
        }), true);
}

void YinYengAudioProcessorEditor::timerCallback() {
    inputMeter.setLevel(processor.getInputPeak());
    outputMeter.setLevel(processor.getOutputPeak());

    const auto db = processor.getAutoGainCompensationDb();
    const auto safe = std::isfinite(db) ? juce::jlimit(-24.0f, 24.0f, db) : 0.0f;
    compensationReadout.setText(juce::String("MATCH ") + (safe >= 0.0f ? "+" : "")
                                    + juce::String(safe, 1) + " dB",
                                juce::dontSendNotification);
    refreshPresetSelection();
    refreshQualityTierLabels();
}

void YinYengAudioProcessorEditor::refreshQualityTierLabels() {
    const auto rate = processor.getSampleRate();
    const auto ecoStages = YinYengAudioProcessor::activeOversamplingStages(2, rate);
    const auto normalStages = YinYengAudioProcessor::activeOversamplingStages(2, rate);
    const auto highStages = YinYengAudioProcessor::activeOversamplingStages(4, rate);
    const auto distinct = highStages != normalStages;
    // ECO and NORMAL are the same oversampling depth at every host rate. They
    // differ only in the stage-0 half-band set (a 51-tap bank against the
    // full 71-tap bank), which measured 9.6 % against 9.5 % of one core and
    // an alias floor that is identical to a tenth of a dB. Never claim two
    // different costs for them.
    juce::ignoreUnused(ecoStages, normalStages);

    // The refresh timer runs at UI rate; only touch the combo when the host
    // rate actually changed, so the control does not fight the attachment.
    if (rate == lastQualityRate && distinct == lastHighDistinct)
        return;

    lastQualityRate = rate;
    lastHighDistinct = distinct;

    // Item IDs follow addItemList({ "ECO", "NORMAL", "HIGH" }, 1).
    quality.changeItemText(3, distinct ? juce::String("HIGH") : juce::String("HIGH = NORMAL"));
    quality.setTooltip(
        distinct
            ? juce::String("ECO and NORMAL share the same 4x oversampling and the same CPU cost; "
                           "they differ only in the half-band filter set. HIGH runs 16x and costs "
                           "about 3.8x the CPU, which is what buys the alias rejection.")
            : juce::String("At this host rate the oversampling stage cap puts HIGH on the same path as "
                           "NORMAL, so it costs the same and sounds identical. ECO differs only in "
                           "its half-band filter set."));
}

void YinYengAudioProcessorEditor::resized() {
    using namespace layout;
    staticLayer = {};
    captions.clear();
    const auto bounds = getLocalBounds();
    auto content = bounds.reduced(margin);

    headerArea = content.removeFromTop(headerHeight);
    content.removeFromTop(sectionGap);
    stripArea = content.removeFromBottom(stripHeight);
    content.removeFromBottom(sectionGap);
    stageArea = content;

    // Header: wordmark on the left; PRESET (+SAVE) and SKIN stacks on the
    // right, each a caption sitting directly on top of its control.
    {
        auto right = headerArea;
        const auto skinWidth = 120;
        const auto saveWidth = 56;
        const auto presetWidth = juce::jlimit(160, 240, headerArea.getWidth() / 4);
        const auto skinColumn = right.removeFromRight(skinWidth);
        right.removeFromRight(lg);
        const auto presetColumn = right.removeFromRight(presetWidth + sm + saveWidth);
        const auto stack = [this](juce::Rectangle<int> column, const char* text) {
            captions.push_back({ text, column.withHeight(labelHeight), typescale::caption, false });
            return column.withTrimmedTop(labelHeight + labelGap).withHeight(controlHeight);
        };
        skinSelector.setBounds(stack(skinColumn, "SKIN"));
        auto presetRow = stack(presetColumn, "PRESET");
        savePreset.setBounds(presetRow.removeFromRight(saveWidth));
        presetRow.removeFromRight(sm);
        presetBrowser.setBounds(presetRow);
    }

    // Stage: IN meter | YIN module | centre column | YANG module | OUT meter.
    // Both modules are mirrored from the outer edges so the pair stays
    // symmetric; any rounding slack lands in the centre column.
    // The emblem is the fulcrum between the two macros, so it gets a wider
    // column than a passive logo would need.
    const auto centreWidth = juce::jlimit(120, 152, bounds.getWidth() / 7);
    const auto moduleWidth = snap((stageArea.getWidth() - 2 * (meterWidth + lg) - centreWidth - 2 * lg) / 2);
    yinModule = { stageArea.getX() + meterWidth + lg, stageArea.getY(), moduleWidth, stageArea.getHeight() };
    yangModule = yinModule.withX(stageArea.getRight() - meterWidth - lg - moduleWidth);
    centreColumn = juce::Rectangle<int>::leftTopRightBottom(yinModule.getRight() + lg, stageArea.getY(),
                                                            yangModule.getX() - lg, stageArea.getBottom());

    const auto placeMacro = [this](juce::Slider& slider, juce::Rectangle<int> module, const char* text) {
        auto inner = module.reduced(modulePadding);
        captions.push_back({ text, inner.removeFromTop(labelHeight), typescale::label, true });
        inner.removeFromTop(sm);
        const auto side = evenFloor(juce::jmin(inner.getWidth(), inner.getHeight() - macroValueHeight));
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, juce::jmin(side, 160), macroValueHeight);
        slider.setBounds(juce::Rectangle<int>(side, side + macroValueHeight).withCentre(inner.getCentre()));
    };
    placeMacro(yinMacro, yinModule, "YIN   ODD HARMONICS");
    placeMacro(yangMacro, yangModule, "YANG   EVEN HARMONICS");
    const auto valueWell = [](const juce::Slider& slider) {
        const auto width = juce::jmin(slider.getWidth(), 112);
        return juce::Rectangle<int>(slider.getX() + (slider.getWidth() - width) / 2,
                                    slider.getBottom() - macroValueHeight, width, macroValueHeight);
    };
    yinValueWell = valueWell(yinMacro);
    yangValueWell = valueWell(yangMacro);

    // Centre column: the taiji emblem sits on the knobs' axis, BALANCE under
    // it, LINK under that - nothing is drawn on top of the emblem.
    const auto knobCentreY = yinMacro.getY() + yinMacro.getWidth() / 2;
    const auto boxSide = evenFloor(juce::jmin(centreColumn.getWidth() - xs, 140));
    emblemBox = juce::Rectangle<int>(boxSide, boxSide).withCentre({ centreColumn.getCentreX(), knobCentreY });
    const auto balanceCaption = juce::Rectangle<int>(centreColumn.getX(), emblemBox.getBottom() + xs,
                                                     centreColumn.getWidth(), labelHeight);
    captions.push_back({ "BALANCE", balanceCaption, typescale::label, true });
    // A dense-plugin control still needs a 32 pt target; the strip toggles keep
    // the 24 pt token because they share the fixed-height utility row.
    const auto linkWidth = juce::jmin(centreColumn.getWidth(), 88);
    linkKnob.setBounds(centreColumn.getCentreX() - linkWidth / 2, balanceCaption.getBottom() + md,
                       linkWidth, 32);

    // Meters share the module's label row and inner height.
    const auto meterTop = yinModule.getY() + modulePadding;
    captions.push_back({ "IN", { stageArea.getX(), meterTop, meterWidth, labelHeight }, typescale::caption, true });
    captions.push_back({ "OUT", { stageArea.getRight() - meterWidth, meterTop, meterWidth, labelHeight },
                         typescale::caption, true });
    const auto meterBody = juce::Rectangle<int>::leftTopRightBottom(0, meterTop + labelHeight + sm, meterWidth,
                                                                     yinModule.getBottom() - modulePadding);
    inputMeter.setBounds(meterBody.withX(stageArea.getX()));
    outputMeter.setBounds(meterBody.withX(stageArea.getRight() - meterWidth));

    // Utility strip: three modules of equal width - TRIM | SWITCHES | QUALITY.
    const auto stripModuleWidth = (stripArea.getWidth() - 2 * lg) / 3;
    trimModule = stripArea.withWidth(stripModuleWidth);
    qualityModule = stripArea.withLeft(stripArea.getRight() - stripModuleWidth);
    toggleModule = juce::Rectangle<int>::leftTopRightBottom(trimModule.getRight() + lg, stripArea.getY(),
                                                            qualityModule.getX() - lg, stripArea.getBottom());
    {
        auto inner = trimModule.reduced(md);
        const char* trimIds[] = { "INPUT", "MIX", "OUTPUT" };
        juce::Slider* trims[] = { &inputTrim, &mix, &outputTrim };
        const auto cellWidth = inner.getWidth() / 3;
        for (int i = 0; i < 3; ++i) {
            auto cell = i < 2 ? inner.removeFromLeft(cellWidth) : inner;
            captions.push_back({ trimIds[i], cell.removeFromTop(labelHeight), typescale::caption, true });
            cell.removeFromTop(xs);
            trims[i]->setTextBoxStyle(juce::Slider::TextBoxBelow, false, cell.getWidth(), trimValueHeight);
            trims[i]->setBounds(cell);
        }
    }
    {
        auto inner = toggleModule.reduced(md);
        const auto gap = juce::jmax(xs, (inner.getHeight() - 3 * toggleHeight) / 2);
        for (auto* toggle : { static_cast<juce::Component*>(&autoGain), static_cast<juce::Component*>(&analogFinish),
                              static_cast<juce::Component*>(&bypass) }) {
            toggle->setBounds(inner.removeFromTop(toggleHeight));
            inner.removeFromTop(gap);
        }
    }
    {
        auto inner = qualityModule.reduced(md);
        captions.push_back({ "QUALITY", inner.removeFromTop(labelHeight), typescale::caption, false });
        inner.removeFromTop(labelGap);
        quality.setBounds(inner.removeFromTop(controlHeight));
        inner.removeFromTop(sm);
        compensationReadout.setBounds(inner.removeFromTop(juce::jmin(inner.getHeight(), 28)));
    }
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    // Everything that does not move is rendered once per size/skin/scale.
    // Per frame only the image blit plus the live emblem and stamp remain.
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (staticLayer.isNull() || !juce::approximatelyEqual(staticLayerScale, scale)
        || staticLayerSize != getLocalBounds().getBottomRight()) {
        const auto w = juce::jmax(1, juce::roundToInt(static_cast<float>(getWidth()) * scale));
        const auto h = juce::jmax(1, juce::roundToInt(static_cast<float>(getHeight()) * scale));
        staticLayer = juce::Image(juce::Image::ARGB, w, h, true);
        juce::Graphics layer(staticLayer);
        layer.addTransform(juce::AffineTransform::scale(static_cast<float>(w) / static_cast<float>(juce::jmax(1, getWidth())),
                                                        static_cast<float>(h) / static_cast<float>(juce::jmax(1, getHeight()))));
        paintStaticLayer(layer);
        staticLayerScale = scale;
        staticLayerSize = getLocalBounds().getBottomRight();
    }
    g.setOpacity(1.0f);
    g.drawImage(staticLayer, getLocalBounds().toFloat());

    const auto& palette = lookAndFeel.getPalette();
    const auto yinShown = shownValue(yinMacro);
    const auto yangShown = shownValue(yangMacro);

    const auto stamp = juce::Rectangle<float>(34.0f, 34.0f)
                           .withCentre({ headerArea.getX() + 17.0f, static_cast<float>(headerArea.getCentreY()) });
    drawTaiji(g, stamp, juce::MathConstants<float>::halfPi, palette, yinShown, yangShown);

    // Central taiji emblem, seated in its recessed medallion. The box
    // reserves room for the trigram skin's bagua ring.
    if (!emblemBox.isEmpty()) {
        const auto box = emblemBox.toFloat();
        const auto trigram = lookAndFeel.getSkin() == YinYengLookAndFeel::Skin::trigram;
        const auto side = box.getWidth() * (trigram ? 0.64f : 0.78f);
        const auto emblem = juce::Rectangle<float>(side, side).withCentre(box.getCentre());
        drawTaiji(g, emblem, (yangShown - yinShown) * juce::MathConstants<float>::pi * 0.5f, palette,
                  yinShown, yangShown);
        g.setGradientFill(material::bevelGradient(emblem, 0.22f, 0.30f));
        g.drawEllipse(emblem.reduced(0.5f), 1.0f);

        if (trigram) {
            static const char* bagua[8] = { "111", "011", "101", "001",
                                            "110", "010", "100", "000" };
            const auto ringRadius = emblem.getWidth() * 0.66f;
            for (int i = 0; i < 8; ++i) {
                const auto a = static_cast<float>(i) * juce::MathConstants<float>::twoPi / 8.0f;
                const auto pos = emblem.getCentre()
                    + juce::Point<float>(std::sin(a), -std::cos(a)) * ringRadius;
                g.setColour(palette.porcelain.withAlpha(0.8f));
                g.fillPath(trigramGlyph(emblem.getWidth() * 0.065f, bagua[i]),
                           juce::AffineTransform::rotation(a).translated(pos));
            }
        }
    }
}

void YinYengAudioProcessorEditor::paintStaticLayer(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    const auto bounds = getLocalBounds().toFloat();

    // Faceplate: lacquered gradient, a faint fixed-seed brushed grain and the
    // existing gold sheen from the light source corner.
    juce::ColourGradient backdrop(palette.slate.brighter(0.04f), bounds.getCentreX(), bounds.getY(),
                                  palette.ink, bounds.getCentreX(), bounds.getBottom(), false);
    g.setGradientFill(backdrop);
    g.fillRect(bounds);
    {
        juce::Random grain(0x59594e47);
        for (int y = 0; y < getHeight(); y += 2) {
            const auto a = grain.nextFloat() * 0.025f;
            g.setColour((grain.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha(a));
            g.fillRect(0.0f, static_cast<float>(y), bounds.getWidth(), 1.0f);
        }
    }
    juce::ColourGradient sheen(palette.antiqueGold.withAlpha(0.10f), bounds.getX(), bounds.getY(),
                               juce::Colours::transparentBlack, bounds.getRight() * 0.72f,
                               bounds.getBottom() * 0.42f, true);
    g.setGradientFill(sheen);
    g.fillRect(bounds);
    juce::ColourGradient vignette(juce::Colours::transparentBlack, bounds.getCentreX(), bounds.getCentreY(),
                                  juce::Colours::black.withAlpha(0.28f), bounds.getX(), bounds.getY(), true);
    g.setGradientFill(vignette);
    g.fillRect(bounds);

    if (!stageArea.isEmpty()) {
        const auto stage = stageArea.toFloat();
        drawTaijiField(g, stage.withHeight(stage.getHeight() * 1.16f).withCentre(stage.getCentre()),
                       juce::MathConstants<float>::halfPi, palette, 0.0f, 0.0f);
    }

    // Rack-ear screws in the side margins, level with the header and strip.
    const auto screwX = static_cast<float>(layout::margin) * 0.5f;
    for (const auto y : { static_cast<float>(headerArea.getCentreY()), static_cast<float>(stripArea.getCentreY()) }) {
        material::screw(g, { screwX, y }, 4.5f, palette, 0.6f);
        material::screw(g, { bounds.getRight() - screwX, y }, 4.5f, palette, 2.2f);
    }

    // Raised modules.
    const auto corner = static_cast<float>(layout::moduleCorner);
    material::raised(g, yinModule.toFloat(), corner, palette.yinPanelTop, palette.yinPanelBottom,
                     juce::Colours::black.withAlpha(0.55f), 6.0f);
    material::raised(g, yangModule.toFloat(), corner,
                     palette.slate.interpolatedWith(palette.yangPaper, 0.26f),
                     palette.ink.interpolatedWith(palette.yangPaper, 0.13f),
                     juce::Colours::black.withAlpha(0.55f), 6.0f);
    for (const auto& area : { trimModule, toggleModule, qualityModule })
        material::raised(g, area.toFloat(), corner, palette.slate.brighter(0.06f), palette.ink.brighter(0.03f),
                         juce::Colours::black.withAlpha(0.55f), 4.0f);
    // Thin accent inlay along each macro module's label row.
    g.setColour(palette.yinTint.withAlpha(0.35f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(yinModule.getCentreX()) - 18.0f,
                                      static_cast<float>(yinModule.getY()) + 1.5f, 36.0f, 1.5f));
    g.setColour(palette.yangTint.withAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(yangModule.getCentreX()) - 18.0f,
                                      static_cast<float>(yangModule.getY()) + 1.5f, 36.0f, 1.5f));

    // Recessed display windows and the emblem medallion.
    for (const auto& well : { yinValueWell, yangValueWell, compensationReadout.getBounds() })
        if (!well.isEmpty())
            material::recessed(g, well.toFloat(), 6.0f, palette.ink.darker(0.35f).withAlpha(0.85f));
    if (!emblemBox.isEmpty()) {
        const auto box = emblemBox.toFloat();
        const auto side = box.getWidth() * 0.92f + 4.0f;
        juce::Path medallion;
        medallion.addEllipse(juce::Rectangle<float>(side, side).withCentre(box.getCentre()));
        material::recessed(g, medallion, palette.ink.darker(0.35f).withAlpha(0.8f));

        // Fixed scale around the rotating taiji. The two halves carry the
        // yin and yang tints so the emblem reads as a balance dial, not a
        // free-floating logo. The trigram skin already has its bagua ring in
        // this band, so ticks there would double up on the same scale.
        if (lookAndFeel.getSkin() != YinYengLookAndFeel::Skin::trigram) {
            const auto outer = box.getWidth() * 0.47f;
            const auto inner = box.getWidth() * 0.425f;
            for (int i = 0; i < 24; ++i) {
                const auto angle = static_cast<float>(i) * juce::MathConstants<float>::twoPi / 24.0f;
                const auto direction = juce::Point<float>(std::sin(angle), -std::cos(angle));
                const auto major = i % 3 == 0;
                const auto from = box.getCentre() + direction * (major ? inner - 1.0f : inner);
                const auto to = box.getCentre() + direction * (major ? outer : outer - 1.0f);
                g.setColour((direction.x < 0.0f ? palette.yinTint : palette.yangTint)
                                .withAlpha(major ? 0.55f : 0.28f));
                g.drawLine({ from, to }, major ? 1.4f : 0.9f);
            }
            const auto index = box.getCentre() + juce::Point<float>(0.0f, -outer);
            juce::Path indexMark;
            // Sits on the rim pointing in, so it never floats past the medallion.
            indexMark.addTriangle(index.x - 2.5f, index.y, index.x + 2.5f, index.y, index.x, index.y + 4.0f);
            g.setColour(palette.porcelain.withAlpha(0.75f));
            g.fillPath(indexMark);
        }
    }

    // Header identity (static parts).
    const auto stamp = juce::Rectangle<float>(34.0f, 34.0f)
                           .withCentre({ headerArea.getX() + 17.0f, static_cast<float>(headerArea.getCentreY()) });
    const auto seal = juce::Rectangle<float>(24.0f, 24.0f)
                          .withCentre(juce::Point<float>(stamp.getRight() + 20.0f,
                                                         static_cast<float>(headerArea.getCentreY())));
    g.setColour(palette.vermilion.withAlpha(0.92f));
    g.fillRoundedRectangle(seal, 3.0f);
    g.setColour(juce::Colour(0xfff4dfb0).withAlpha(0.45f));
    g.drawRoundedRectangle(seal.reduced(2.0f), 2.0f, 1.0f);
    g.setColour(juce::Colour(0xfff4dfb0).withAlpha(0.92f));
    g.setFont(lookAndFeel.captionFont(typescale::label, true).withExtraKerningFactor(0.14f));
    g.drawFittedText("YY", seal.toNearestInt(), juce::Justification::centred, 1);

    const auto wordmark = headerArea.withTrimmedLeft(static_cast<int>(seal.getRight()) - headerArea.getX() + layout::md);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.setFont(lookAndFeel.titleFont(typescale::title, true));
    g.drawFittedText("YIN & YENG", wordmark.withHeight(28).withY(headerArea.getCentreY() - 22).translated(0, 1),
                     juce::Justification::centredLeft, 1);
    g.setColour(palette.porcelain);
    g.drawFittedText("YIN & YENG", wordmark.withHeight(28).withY(headerArea.getCentreY() - 22),
                     juce::Justification::centredLeft, 1);
    g.setColour(palette.muted);
    g.setFont(lookAndFeel.captionFont(typescale::caption).withExtraKerningFactor(0.08f));
    g.drawFittedText("TAIJI HARMONIC PRESENCE ENGINE", wordmark.withHeight(14).withY(headerArea.getCentreY() + 8),
                     juce::Justification::centredLeft, 1);

    // Engraved divider centred in the header/stage gap.
    const auto dividerY = static_cast<float>(headerArea.getBottom() + layout::sectionGap / 2);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(headerArea.getX()), dividerY - 1.0f,
                                      static_cast<float>(headerArea.getWidth()), 1.0f));
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(headerArea.getX()), dividerY,
                                      static_cast<float>(headerArea.getWidth()), 1.0f));
    g.setColour(palette.antiqueGold.withAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(headerArea.getX()), dividerY - 1.0f, 74.0f, 2.0f));

    // Silk-screened captions with a one-pixel engraved shadow.
    for (const auto& caption : captions) {
        auto captionColour = palette.muted.brighter(0.12f);
        if (caption.text.startsWith("YIN") || caption.text == "IN")
            captionColour = palette.yinTint.withAlpha(0.92f);
        else if (caption.text.startsWith("YANG") || caption.text == "OUT")
            captionColour = palette.yangTint.withAlpha(0.92f);
        const auto justification = caption.centred ? juce::Justification::centred : juce::Justification::centredLeft;
        g.setFont(lookAndFeel.captionFont(caption.size, true).withExtraKerningFactor(0.06f));
        g.setColour(juce::Colours::black.withAlpha(0.40f));
        g.drawFittedText(caption.text, caption.area.translated(0, 1), justification, 1);
        g.setColour(captionColour);
        g.drawFittedText(caption.text, caption.area, justification, 1);
    }
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
