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
        case YinYengLookAndFeel::Skin::yinYang:
        default:
            // Ink and paper: yin is cold moonlit silver, yang is warm sunlit gold.
            return { juce::Colour(0xff050506), juce::Colour(0xff141417), juce::Colour(0xfff7f1e3),
                     juce::Colour(0xffa39c8d), juce::Colour(0xff5aa6f5), juce::Colour(0xfff7b82b),
                     juce::Colour(0xfff8e7b8), juce::Colour(0x22ffffff), juce::Colour(0xffd13b2e),
                     juce::Colour(0xffdba53c),
                     juce::Colour(0xff1b2c44), juce::Colour(0xff7d5c14), juce::Colour(0xff17171b), juce::Colour(0xff08080a), juce::Colour(0xff55524b) };
    }
}

constexpr float rotaryStart = juce::MathConstants<float>::pi * 1.25f;
constexpr float rotaryEnd   = juce::MathConstants<float>::pi * 2.75f;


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
        const auto bits = order[yin || startAngle > endAngle ? i : 7 - i];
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

    g.setColour(palette.yangPaper);
    g.fillEllipse(circle);
    g.setColour(palette.ink);
    g.fillPath(light, transform);

    const auto yin01 = juce::jlimit(0.0f, 1.0f, yinLevel);
    const auto yang01 = juce::jlimit(0.0f, 1.0f, yangLevel);
    const auto eyeYang = r * (0.17f + 0.05f * yang01);
    const auto eyeYin = r * (0.17f + 0.05f * yin01);
    const auto upper = juce::Point<float>(0.0f, -r * 0.5f).transformedBy(transform);
    const auto lower = juce::Point<float>(0.0f, r * 0.5f).transformedBy(transform);
    // Each eye takes the opposite colour: the seed of yin inside yang and of yang inside yin.
    g.setColour(palette.ink);
    g.fillEllipse(juce::Rectangle<float>(eyeYin * 2.0f, eyeYin * 2.0f).withCentre(upper));
    g.setColour(palette.yangPaper);
    g.fillEllipse(juce::Rectangle<float>(eyeYang * 2.0f, eyeYang * 2.0f).withCentre(lower));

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

// ---- Pre-rendered materials -------------------------------------------------
// Vector gradients cannot make metal, glaze or wood read as real, so the knob
// body and the staff are shaded per pixel from a height field with a fixed key
// light (top left), an environment reflection and ambient occlusion.

float smoothStep(float edge0, float edge1, float x) noexcept {
    const auto t = juce::jlimit(0.0f, 1.0f, (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// Skirt, recess and cap radii as fractions of the dial radius; the renderer
// and the overlays drawn on top must agree on them.
struct KnobRadii { float skirt, recess, cap; };
KnobRadii knobRadii(float radius, bool macro) noexcept {
    const auto skirt = radius * (macro ? 0.83f : 0.845f);
    const auto recess = skirt * (macro ? 0.80f : 0.80f);
    return { skirt, recess, recess * (macro ? 0.93f : 0.90f) };
}

struct Material {
    juce::Colour base;
    float ambient, diffuse, reflection, specular, shininess;
    bool metal;
};

struct Rgb { float r = 0.0f, g = 0.0f, b = 0.0f; };

constexpr float lightX = -0.42f, lightY = -0.54f, lightZ = 0.73f;

Rgb shade(float nx, float ny, float nz, float lx, float ly, float lz, const Material& m, float occlusion) noexcept {
    const auto diffuse = juce::jmax(0.0f, nx * lx + ny * ly + nz * lz);
    auto hx = lx, hy = ly, hz = lz + 1.0f;
    const auto hl = std::sqrt(hx * hx + hy * hy + hz * hz);
    hx /= hl; hy /= hl; hz /= hl;
    const auto spec = std::pow(juce::jmax(0.0f, nx * hx + ny * hy + nz * hz), m.shininess) * m.specular;
    // Reflected view ray: a soft studio sky above-left, dark floor below.
    const auto rx = 2.0f * nz * nx, ry = 2.0f * nz * ny;
    const auto sky = juce::jlimit(0.0f, 1.0f, 0.5f - 0.55f * (ry + 0.45f * rx));
    const auto strip = std::exp(-(ry + 0.55f) * (ry + 0.55f) / 0.02f); // soft-box reflection
    const auto env = m.reflection * (0.05f + 0.6f * sky * sky * sky + 0.5f * strip);
    const auto br = m.base.getFloatRed(), bg = m.base.getFloatGreen(), bb = m.base.getFloatBlue();
    const auto tint = [&](float c) { return m.metal ? c : 0.85f + 0.15f * c; };
    const auto light = (m.ambient + m.diffuse * diffuse) * occlusion;
    return { br * light + tint(br) * env * occlusion + spec * tint(br),
             bg * light + tint(bg) * env * occlusion + spec * tint(bg),
             bb * light + tint(bb) * env * occlusion + spec * tint(bb) };
}

void writePixel(juce::Image::BitmapData& data, int x, int y, Rgb c, float coverage, float shadow) {
    // Premultiplied "over" of the lit surface onto its own drop shadow.
    const auto a = coverage + shadow * (1.0f - coverage);
    const auto clamp = [](float v) { return juce::jlimit(0.0f, 1.0f, v); };
    data.setPixelColour(x, y, juce::Colour::fromFloatRGBA(a > 0.0f ? clamp(c.r) * coverage / a : 0.0f,
                                                          a > 0.0f ? clamp(c.g) * coverage / a : 0.0f,
                                                          a > 0.0f ? clamp(c.b) * coverage / a : 0.0f, a));
}

juce::Image renderKnobBody(int pixels, int role, const YinYengPalette& palette) {
    juce::Image image(juce::Image::ARGB, pixels, pixels, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);
    const auto macro = role != YinYengLookAndFeel::macroNone;
    const auto glaze = role == YinYengLookAndFeel::macroYang;
    const auto half = static_cast<float>(pixels) * 0.5f;
    const auto radii = knobRadii(half, macro);
    const auto skirtR = radii.skirt, recessR = radii.recess, capR = radii.cap;
    const auto outerBevel = skirtR * 0.07f, wallWidth = skirtR * 0.03f, capBevel = capR * 0.08f;
    const auto skirtH = skirtR * 0.10f, floorH = skirtR * 0.02f, capH = skirtR * 0.13f, dome = capR * (glaze ? 0.12f : 0.04f);
    const auto ridges = macro ? 60.0f : 30.0f;
    const auto ridgeAmp = skirtR * 0.006f;
    // Turned rings on metal caps; their sum is what draws the conical highlight.
    const auto ringK = glaze ? 0.0f : juce::MathConstants<float>::twoPi / juce::jmax(2.2f, capR * 0.035f);
    const auto ringAmp = 0.07f;

    // Neutral nickel and gunmetal so the metal reads as metal on every skin;
    // only the Yang cap takes the skin's paper colour, as a porcelain glaze.
    const Material skirt { glaze ? juce::Colour(0xffd6d3cc).interpolatedWith(palette.yangPaper, 0.25f)
                                 : juce::Colour(0xff8a8e94).interpolatedWith(palette.slate, 0.15f),
                           0.08f, 0.25f, 0.95f, 1.0f, 60.0f, true };
    const Material cap = glaze
        ? Material { palette.yangPaper.brighter(0.05f), 0.30f, 0.72f, 0.18f, 0.65f, 160.0f, false }
        : Material { juce::Colour(0xff34373c).interpolatedWith(palette.ink, 0.25f), 0.10f, 0.30f, 0.90f, 0.85f, 40.0f, true };
    const Material floor { palette.ink.darker(0.3f), 0.25f, 0.30f, 0.10f, 0.05f, 10.0f, false };

    const auto sx = skirtR * 0.03f, sy = skirtR * 0.07f;
    for (int y = 0; y < pixels; ++y) {
        for (int x = 0; x < pixels; ++x) {
            const auto px = static_cast<float>(x) + 0.5f - half;
            const auto py = static_cast<float>(y) + 0.5f - half;
            const auto r = std::sqrt(px * px + py * py);
            const auto rs = std::sqrt((px - sx) * (px - sx) + (py - sy) * (py - sy));
            const auto shadow = juce::jmax((1.0f - smoothStep(skirtR * 0.90f, skirtR * 1.16f, rs)) * (glaze ? 0.42f : 0.62f),
                                           (1.0f - smoothStep(skirtR * 0.98f, skirtR * 1.04f, r)) * 0.55f);
            const auto coverage = juce::jlimit(0.0f, 1.0f, skirtR - r + 0.5f);
            if (coverage <= 0.0f) {
                writePixel(data, x, y, {}, 0.0f, shadow);
                continue;
            }

            float dhdr = 0.0f, dhdt = 0.0f, occlusion = 1.0f;
            const Material* m = &skirt;
            if (r >= skirtR - outerBevel) {
                const auto t = (skirtR - r) / outerBevel;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = -skirtH * (1.0f - t) / f / outerBevel;
            } else if (r >= recessR + wallWidth) {
                const auto theta = std::atan2(py, px);
                dhdt = -ridgeAmp * ridges * std::sin(ridges * theta);
            } else if (r >= recessR) {
                const auto t = (r - recessR) / wallWidth;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = (skirtH - floorH) * (1.0f - t) / f / wallWidth;
                occlusion = 0.55f + 0.45f * t;
            } else if (r >= capR) {
                m = &floor;
                occlusion = 0.45f;
            } else if (r >= capR - capBevel) {
                const auto t = (capR - r) / capBevel;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = -(capH - floorH) * (1.0f - t) / f / capBevel;
                m = &cap;
                occlusion = 0.75f + 0.25f * t;
            } else {
                dhdr = -2.0f * dome * r / (capR * capR) + ringAmp * ringK * std::cos(ringK * r);
                m = &cap;
            }

            const auto c = r > 0.0f ? px / r : 1.0f, s = r > 0.0f ? py / r : 0.0f;
            const auto gx = dhdr * c - (r > 0.0f ? dhdt / r : 0.0f) * s;
            const auto gy = dhdr * s + (r > 0.0f ? dhdt / r : 0.0f) * c;
            const auto nl = std::sqrt(gx * gx + gy * gy + 1.0f);
            writePixel(data, x, y, shade(-gx / nl, -gy / nl, 1.0f / nl, lightX, lightY, lightZ, *m, occlusion),
                       coverage, shadow);
        }
    }
    return image;
}

// Forged wrought-iron rod anchored at the pivot (0, 0) with a domed rivet cap
// covering the root; rotated screen light keeps the highlight fixed on screen.
juce::Image renderIronRod(float rodLen, float rRoot, float rTip, float rivetR,
                          float angle, bool onDarkCap, const YinYengPalette& palette) {
    const int pad = 2;
    const int halfW = juce::jmax(2, static_cast<int>(std::ceil(rivetR)) + pad);
    const int pivotY = juce::jmax(2, static_cast<int>(std::ceil(rodLen)) + pad);
    const int width = halfW * 2;
    const int height = pivotY + halfW;

    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);

    const auto cosA = std::cos(angle), sinA = std::sin(angle);
    const auto lx = lightX * cosA + lightY * sinA, ly = -lightX * sinA + lightY * cosA;
    // The dark iron disappears into a black cap, so that side forges a lighter scale.
    const auto darkScale = juce::Colour(onDarkCap ? 0xff6c7179u : 0xff34373cu).interpolatedWith(palette.slate, 0.10f);
    const auto wornEdge  = juce::Colour(onDarkCap ? 0xffb6bcc4u : 0xff7e848du).interpolatedWith(palette.porcelain, 0.12f);
    const auto detailFade = smoothStep(2.2f, 4.5f, rRoot);
    const auto collarFade = smoothStep(4.5f, 8.5f, rivetR);
    const auto invScale = 1.0f / juce::jmax(1.5f, rRoot);

    const auto hammer = [](float tx, float ty) noexcept {
        const auto w1 = std::sin(tx * 2.6f + ty * 1.9f + 0.4f) * std::cos(ty * 1.5f - tx * 1.2f);
        const auto w2 = std::sin(ty * 3.3f - tx * 2.1f + 1.7f) * std::cos(tx * 2.9f + ty * 0.8f);
        const auto w3 = std::sin((tx + ty) * 4.5f + 2.3f);
        const auto raw = 0.50f * w1 + 0.35f * w2 + 0.15f * w3;
        return raw - 0.22f * raw * raw;
    };
    const auto hammerWithSlope = [&hammer](float tx, float ty) noexcept {
        constexpr auto eps = 0.08f;
        return std::array<float, 3> { hammer(tx, ty),
                                      (hammer(tx + eps, ty) - hammer(tx - eps, ty)) * (0.5f / eps),
                                      (hammer(tx, ty + eps) - hammer(tx, ty - eps)) * (0.5f / eps) };
    };

    const auto ironMaterial = [&](float wear) noexcept {
        const auto w = juce::jlimit(0.0f, 1.0f, wear);
        return Material { darkScale.interpolatedWith(wornEdge, w * 0.62f),
                          0.16f, 0.50f, 0.38f + 0.22f * w, 0.46f + 0.28f * w,
                          14.0f + 8.0f * w, true };
    };

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto ux = static_cast<float>(x) + 0.5f - static_cast<float>(halfW);
            const auto uy = static_cast<float>(y) + 0.5f - static_cast<float>(pivotY);
            const auto pr = std::sqrt(ux * ux + uy * uy);

            const auto along = juce::jlimit(0.0f, 1.0f, -uy / juce::jmax(1.0f, rodLen));
            const auto halfHere = rRoot + (rTip - rRoot) * along;
            const auto tipCentreY = -rodLen + rTip;
            const auto qy = juce::jmin(0.0f, juce::jmax(tipCentreY, uy));
            const auto dx = ux / halfHere;
            const auto dy = (uy - qy) / juce::jmax(1.0f, rTip);
            const auto d = std::sqrt(dx * dx + dy * dy);
            const auto rodCov = uy <= 0.0f
                ? juce::jlimit(0.0f, 1.0f, (1.0f - d) * halfHere + 0.5f)
                : 0.0f;
            const auto rivetCov = juce::jlimit(0.0f, 1.0f, rivetR - pr + 0.5f);
            if (rodCov <= 0.0f && rivetCov <= 0.0f)
                continue;

            Rgb rodRgb, rivetRgb;
            if (rodCov > 0.0f && rivetCov < 1.0f) {
                const auto dc = juce::jmin(1.0f, d);
                const auto bevel = smoothStep(0.56f, 0.95f, dc);
                const auto radialSlope = dc * (0.38f + 0.54f * bevel);
                auto nx = d > 1.0e-4f ? (dx / d) * radialSlope : 0.0f;
                auto ny = d > 1.0e-4f ? (dy / d) * radialSlope : 0.0f;

                const auto [hVal, dhdx, dhdy] = hammerWithSlope(ux * invScale, uy * invScale);
                const auto hammerAmp = 0.075f * detailFade * (1.0f - 0.55f * bevel);
                nx -= hammerAmp * dhdx;
                ny -= hammerAmp * dhdy;
                const auto nz = std::sqrt(juce::jmax(0.08f, 1.0f - nx * nx - ny * ny));
                const auto nl = std::sqrt(nx * nx + ny * ny + nz * nz);

                const auto shoulder = smoothStep(0.52f, 0.78f, dc) * (1.0f - smoothStep(0.90f, 1.0f, dc));
                const auto tipWear = smoothStep(0.72f, 0.98f, along) * 0.35f;
                const auto wear = shoulder * (0.65f + 0.35f * (0.5f + 0.5f * hVal))
                                + tipWear + juce::jmax(0.0f, hVal) * 0.22f * detailFade;
                const auto rivetAO = 0.45f + 0.55f * smoothStep(rivetR, rivetR * 1.38f, pr);
                const auto scaleAO = 1.0f + 0.08f * juce::jmin(0.0f, hVal) * detailFade;
                rodRgb = shade(nx / nl, ny / nl, nz / nl, lx, ly, lightZ,
                               ironMaterial(wear), rivetAO * scaleAO);
            }

            if (rivetCov > 0.0f) {
                const auto rn = juce::jmin(1.0f, pr / juce::jmax(1.0f, rivetR));
                const auto outerBevel = smoothStep(0.74f, 0.98f, rn);
                const auto groove = std::exp(-((rn - 0.48f) * (rn - 0.48f)) / 0.0035f) * collarFade;
                const auto baseSlope = rn < 0.48f ? (rn / 0.48f) * 0.40f
                                                  : 0.22f * rn + 0.68f * outerBevel;
                const auto rSlope = juce::jlimit(-0.85f, 0.92f,
                                                 baseSlope - 0.22f * ((rn - 0.48f) / 0.06f) * groove);
                auto nx = pr > 1.0e-4f ? (ux / pr) * rSlope : 0.0f;
                auto ny = pr > 1.0e-4f ? (uy / pr) * rSlope : 0.0f;

                const auto [hVal, dhdx, dhdy] = hammerWithSlope(ux * invScale * 0.9f + 3.7f,
                                                                uy * invScale * 0.9f - 2.1f);
                const auto hammerAmp = 0.065f * detailFade * (1.0f - 0.6f * outerBevel);
                nx -= hammerAmp * dhdx;
                ny -= hammerAmp * dhdy;
                const auto nz = std::sqrt(juce::jmax(0.08f, 1.0f - nx * nx - ny * ny));
                const auto nl = std::sqrt(nx * nx + ny * ny + nz * nz);

                const auto rimWear = smoothStep(0.66f, 0.84f, rn) * (1.0f - smoothStep(0.92f, 1.0f, rn));
                const auto pinWear = (1.0f - smoothStep(0.12f, 0.44f, rn)) * 0.30f * collarFade;
                const auto wear = rimWear * (0.70f + 0.30f * (0.5f + 0.5f * hVal))
                                + pinWear + juce::jmax(0.0f, hVal) * 0.18f * detailFade;
                rivetRgb = shade(nx / nl, ny / nl, nz / nl, lx, ly, lightZ,
                                 ironMaterial(wear), 1.0f - 0.36f * groove);
            }

            const auto outCov = rivetCov + rodCov * (1.0f - rivetCov);
            const auto wRivet = outCov > 0.0f ? rivetCov / outCov : 0.0f;
            const auto wRod = 1.0f - wRivet;
            writePixel(data, x, y,
                       { rivetRgb.r * wRivet + rodRgb.r * wRod,
                         rivetRgb.g * wRivet + rodRgb.g * wRod,
                         rivetRgb.b * wRivet + rodRgb.b * wRod },
                       outCov, 0.0f);
        }
    }
    return image;
}

juce::Label* sliderTextBox(juce::Slider& slider) noexcept {
    for (auto* child : slider.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            return label;
    return nullptr;
}

} // namespace

//==============================================================================
YinYengLookAndFeel::YinYengLookAndFeel() {
    applyPalette();
}

void YinYengLookAndFeel::setSkin(Skin requestedSkin) {
    if (skin == requestedSkin)
        return;
    skin = requestedSkin;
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
}

void YinYengLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle,
                                          juce::Slider& slider) {
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto side = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto role = roleOf(slider);
    if (role == macroYang && linkedYangPosition >= 0.0f)
        sliderPos = linkedYangPosition;
    const auto isMacro = (role != macroNone);
    const auto isSmall = !isMacro || (side < 90.0f);

    // Keep dial compact enough for outer shadow and glow while maximizing body size.
    const auto dialMargin = juce::jmax(2.0f, side * 0.025f);
    const auto dial = juce::Rectangle<float>(side, side).withCentre(bounds.getCentre()).reduced(dialMargin);
    const auto centre = dial.getCentre();
    const auto radius = dial.getWidth() * 0.5f;
    const auto tint = roleTint(role, palette);
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto trackWidth = isSmall ? juce::jmax(2.2f, radius * 0.080f) : juce::jmax(2.8f, radius * 0.065f);

    if (skin == Skin::trigram && role != macroNone) {
        // The trigram ticks live outside the dial radius; shrinking the whole
        // dial keeps the 3/9-o'clock glyphs inside the slider bounds.
        drawTrigramDial(g, centre, radius * 0.86f, sliderPos, startAngle, endAngle,
                        role, palette, slider.hasKeyboardFocus(false));
        return;
    }

    const auto trackRadius = radius - trackWidth * 0.70f;
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(role == macroYang ? palette.yangTrack : palette.yinTrack);
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (sliderPos > 0.0005f) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
        g.setColour(tint.withAlpha(0.24f));
        g.strokePath(value, juce::PathStrokeType(trackWidth * 2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(tint);
        g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Harmonic tick ring on panel around macro knobs.
    if (isMacro) {
        const auto ticks = 16;
        const auto tickOuter = trackRadius - trackWidth * 0.80f;
        for (int i = 0; i <= ticks; ++i) {
            const auto proportion = static_cast<float>(i) / static_cast<float>(ticks);
            const auto tickAngle = startAngle + proportion * (endAngle - startAngle);
            const auto emphasised = (role == macroYin) ? (i % 2 == 1) : (i % 2 == 0);
            const auto tickInner = tickOuter - (emphasised ? radius * 0.055f : radius * 0.035f);
            const juce::Point<float> a(centre.x + std::sin(tickAngle) * tickOuter,
                                       centre.y - std::cos(tickAngle) * tickOuter);
            const juce::Point<float> b(centre.x + std::sin(tickAngle) * tickInner,
                                       centre.y - std::cos(tickAngle) * tickInner);
            const auto dormant = role == macroYang ? palette.ink : palette.porcelain;
            g.setColour(emphasised ? tint.withAlpha(proportion <= sliderPos ? 0.95f : 0.35f)
                                   : dormant.withAlpha(proportion <= sliderPos ? 0.45f : 0.16f));
            g.drawLine({ a, b }, emphasised ? 1.5f : 1.0f);
        }
    }

    // Knob body: shaded per pixel once per size and skin, then reused.
    const auto capRadius = knobRadii(radius, isMacro).cap;
    const auto scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto pixels = juce::roundToInt(dial.getWidth() * scale);
    auto& material = knobMaterials[static_cast<std::size_t>(role)];
    if (!material.body.isValid() || material.pixels != pixels || material.skin != skin)
        material = { renderKnobBody(pixels, role, palette), pixels, skin };
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.setOpacity(1.0f); // drawImage inherits the alpha of the last colour (the tick ring)
    g.drawImage(material.body, dial);

    // Taiji-fragment wash on cap face.
    if (role == macroYin || role == macroYang) {
        const auto comma = buildYinComma(capRadius);
        const auto commaTransform = (role == macroYang)
            ? juce::AffineTransform::scale(-1.0f, 1.0f).translated(centre)
            : juce::AffineTransform::translation(centre);
        g.setColour(tint.withAlpha(0.04f + 0.16f * sliderPos));
        g.fillPath(comma, commaTransform);
    }

    if (isMacro) {
        const auto eyeOffset = juce::Point<float>(0.0f, -capRadius * 0.35f).rotatedAboutOrigin(angle * 0.18f);
        const auto eyeRadius = capRadius * 0.11f;
        const auto eye = juce::Rectangle<float>(eyeRadius * 2.0f, eyeRadius * 2.0f).withCentre(centre + eyeOffset);
        g.setColour(palette.ink.withAlpha(0.28f));
        g.drawEllipse(eye.expanded(0.4f), 0.6f);
        g.setColour(role == macroYang ? palette.ink.withAlpha(0.35f) : palette.porcelain.withAlpha(0.25f));
        g.fillEllipse(eye);
    }

    // Forged iron rod anchored at the exact knob centre under a central rivet cap.
    {
        const auto ptrOuter = capRadius * 0.92f;
        const auto rodWidth = isSmall ? juce::jmax(3.2f, capRadius * 0.20f)
                                      : juce::jmax(5.2f, capRadius * 0.13f);
        const auto rRoot = rodWidth * 0.56f;
        const auto rTip  = rodWidth * 0.40f;
        const auto rivetRadius = juce::jmax(rRoot * 1.55f,
                                            isSmall ? juce::jmax(2.9f, capRadius * 0.22f)
                                                    : juce::jmax(5.0f, capRadius * 0.145f));
        juce::Path shadowPath;
        shadowPath.setUsingNonZeroWinding(true);
        shadowPath.startNewSubPath(-rRoot, 0.0f);
        shadowPath.lineTo(-rTip, -ptrOuter + rTip);
        shadowPath.quadraticTo(0.0f, -ptrOuter - rTip * 0.25f, rTip, -ptrOuter + rTip);
        shadowPath.lineTo(rRoot, 0.0f);
        shadowPath.closeSubPath();
        shadowPath.addEllipse(-rivetRadius, -rivetRadius, rivetRadius * 2.0f, rivetRadius * 2.0f);
        shadowPath.applyTransform(juce::AffineTransform::rotation(angle).translated(centre));
        juce::DropShadow(palette.ink.withAlpha(role == macroYang ? 0.48f : 0.78f),
                         juce::jmax(2, juce::roundToInt(rodWidth * 0.65f)),
                         { juce::roundToInt(rodWidth * 0.32f), juce::roundToInt(rodWidth * 0.52f) })
            .drawForPath(g, shadowPath);

        // shortcut: re-shades on every repaint, cache per angle and size if the GUI shows up in a profile.
        const auto rod = renderIronRod(ptrOuter * scale, rRoot * scale, rTip * scale,
                                       rivetRadius * scale, angle, role != macroYang, palette);
        const auto pivotX = static_cast<float>(rod.getWidth()) * 0.5f;
        const auto pivotY = static_cast<float>(rod.getHeight() - rod.getWidth() / 2);
        g.setOpacity(1.0f);
        g.drawImageTransformed(rod, juce::AffineTransform::scale(1.0f / scale)
                                        .translated(-pivotX / scale, -pivotY / scale)
                                        .rotated(angle)
                                        .translated(centre));
    }

    if (slider.hasKeyboardFocus(false)) {
        g.setColour(tint.withAlpha(0.55f));
        g.drawEllipse(dial.reduced(1.0f), 1.4f);
    }
}

void YinYengLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool /*down*/) {
    const auto& palette = this->palette;
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const auto on = button.getToggleState();
    const auto accent = button.getComponentID() == "bypass" ? palette.yangTint : palette.yinTint;

    g.setColour(on ? accent.withAlpha(0.18f) : palette.slate.darker(0.12f));
    g.fillRoundedRectangle(bounds, bounds.getHeight() * 0.5f);
    g.setColour(on ? accent.withAlpha(0.85f) : palette.hairline);
    g.drawRoundedRectangle(bounds, bounds.getHeight() * 0.5f, on ? 1.4f : 1.0f);

    const auto lampSize = bounds.getHeight() * 0.42f;
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize)
                          .withCentre({ bounds.getX() + bounds.getHeight() * 0.5f, bounds.getCentreY() });
    g.setColour(on ? accent : palette.toggleLampOff);
    g.fillEllipse(lamp);
    if (on) {
        g.setColour(accent.withAlpha(0.28f));
        g.fillEllipse(lamp.expanded(lampSize * 0.45f));
        g.setColour(palette.ink);
        g.fillEllipse(lamp.reduced(lampSize * 0.30f));
    } else {
        g.setColour(palette.muted);
        const auto slash = lamp.reduced(lampSize * 0.24f);
        g.drawLine({ slash.getBottomLeft(), slash.getTopRight() }, 1.4f);
    }

    auto textArea = bounds.withTrimmedLeft(bounds.getHeight()).reduced(4.0f, 0.0f);
    g.setColour(on ? palette.porcelain : palette.muted.brighter(highlighted ? 0.4f : 0.0f));
    g.setFont(captionFont(juce::jlimit(11.0f, 12.0f, bounds.getHeight() * 0.42f), true));
    if (textArea.getWidth() >= 24.0f) // a lamp-only pill has no room for a caption
        g.drawFittedText(button.getButtonText(), textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void YinYengLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box) {
    const auto& palette = this->palette;
    const auto bounds = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(1.0f);
    const auto corner = juce::jmin(8.0f, bounds.getHeight() * 0.32f);
    g.setColour(palette.slate.darker(0.12f));
    g.fillRoundedRectangle(bounds, corner);
    g.setColour(box.hasKeyboardFocus(false) ? palette.yinTint.withAlpha(0.55f) : palette.hairline);
    g.drawRoundedRectangle(bounds, corner, 1.0f);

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
    label.setFont(captionFont(juce::jlimit(12.0f, 15.0f, box.getHeight() * 0.48f)));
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
    label->setFont(captionFont(role == macroNone ? 13.0f : 20.0f, role != macroNone));
    if (role != macroNone) {
        label->setColour(juce::Label::textColourId, roleTint(role, palette));
        label->setAlpha(0.0f);
    }
    return label;
}

juce::Font YinYengLookAndFeel::getLabelFont(juce::Label& label) {
    // Honour explicitly assigned fonts (value readouts) and only enforce a floor.
    auto font = label.getFont();
    if (font.getHeight() < 11.0f)
        font.setHeight(11.0f);
    return font;
}

juce::Font YinYengLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight) {
    return captionFont(juce::jlimit(12.0f, 15.0f, static_cast<float>(buttonHeight) * 0.48f), true);
}

juce::Font YinYengLookAndFeel::getPopupMenuFont() {
    return captionFont(15.0f);
}

// shortcut: Hiragino Sans and Hiragino Mincho ProN ship with macOS 11+; bundle fonts when Windows ships.
juce::Font YinYengLookAndFeel::captionFont(float size, bool bold) const {
    // Hiragino Sans names its weights W0-W9; a plain "bold" flag falls back to the thin W3.
    return juce::Font(juce::FontOptions("Hiragino Sans", bold ? "W6" : "W3", juce::jmax(11.0f, size)));
}

juce::Font YinYengLookAndFeel::titleFont(float size, bool bold) const {
    return juce::Font(juce::FontOptions("Hiragino Mincho ProN", size,
                                        bold ? juce::Font::bold : juce::Font::plain));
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

float YinYengMeter::yForDb(float db) const noexcept {
    return static_cast<float>(getHeight()) - 2.0f
         - (static_cast<float>(getHeight()) - 4.0f) * (db + 60.0f) / 72.0f;
}

void YinYengMeter::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    const auto corner = bounds.getWidth() * 0.5f;
    const auto* yyLookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&getLookAndFeel());
    const auto porcelain = findColour(juce::Label::textColourId);
    const auto accent = yyLookAndFeel != nullptr
        ? (output ? yyLookAndFeel->getPalette().yangTint : yyLookAndFeel->getPalette().yinTint)
        : porcelain;
    g.setColour(findColour(juce::ComboBox::backgroundColourId).darker(0.22f));
    g.fillRoundedRectangle(bounds, corner);
    g.setColour(findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 1.0f);

    // Yao segments: a solid yang stroke per lit cell, a broken yin pair when off.
    const auto inner = bounds.reduced(2.0f);
    const auto unlit = yyLookAndFeel != nullptr ? yyLookAndFeel->getPalette().yinTrack : porcelain.withAlpha(0.2f);
    const int cells = 30;
    const auto row = inner.getHeight() / cells;
    const auto bar = row * 0.30f;
    const auto gap = inner.getWidth() * 0.075f;
    for (int i = 0; i < cells; ++i) {
        const auto y = inner.getBottom() - (i + 1) * row + (row - bar) * 0.5f;
        if (static_cast<float>(i) / cells < level) {
            g.setColour(accent);
            g.fillRect(inner.getX(), y, inner.getWidth(), bar);
        } else {
            g.setColour(unlit);
            g.fillRect(inner.getX(), y, inner.getWidth() * 0.5f - gap, bar);
            g.fillRect(inner.getX() + inner.getWidth() * 0.5f + gap, y,
                       inner.getWidth() * 0.5f - gap, bar);
        }
    }

    if (hold > 0.01f) {
        const auto y = inner.getBottom() - inner.getHeight() * hold;
        g.setColour(porcelain.withAlpha(0.85f));
        g.fillRect(juce::Rectangle<float>(inner.getX(), y - 1.0f, inner.getWidth(), 2.0f));
    }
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
    quality.setTooltip("Eco, Normal and High trade CPU for oversampling headroom and alias rejection.");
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
    analogFinish.setButtonText("ANALOG");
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
    compensationReadout.setFont(lookAndFeel.captionFont(15.0f, true));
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

    const std::pair<juce::Label*, const char*> levelReadouts[] = { { &inputReadout, "inputReadout" },
                                                                   { &outputReadout, "outputReadout" },
                                                                   { &deltaReadout, "deltaReadout" } };
    for (const auto& [label, id] : levelReadouts) {
        label->setComponentID(id);
        label->setTitle(id);
        label->setJustificationType(juce::Justification::centred);
        label->setFont(lookAndFeel.captionFont(11.5f, true));
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*label);
    }
    inputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yinTint);
    outputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yangTint);
    deltaReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().muted);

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
    syncLinkedYang();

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
    yinMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 120, 26);
    yangMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 120, 26);
    for (auto* anySlider : { &yinMacro, &yangMacro, &mix, &inputTrim, &outputTrim })
        anySlider->updateText();
    bindMacroTextBoxes();

    yinMacro.addKeyListener(&yinWatcher);
    yangMacro.addKeyListener(&yangWatcher);
    yinMacro.onDragStart  = [this] { showMacroReadout(0); };
    yinMacro.onDragEnd    = [this] { showMacroReadout(0); };
    yangMacro.onDragStart = [this] { showMacroReadout(1); };
    yangMacro.onDragEnd   = [this] { showMacroReadout(1); };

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
    startTimerHz(30);
}

YinYengAudioProcessorEditor::~YinYengAudioProcessorEditor() {
    stopTimer();
    yinMacro.removeKeyListener(&yinWatcher);
    yangMacro.removeKeyListener(&yangWatcher);
    tooltipWindow.reset();
    setLookAndFeel(nullptr);
}

bool YinYengAudioProcessorEditor::MacroInputWatcher::keyPressed(
    const juce::KeyPress& key, juce::Component*) {
    // Only these keys move a rotary slider; anything else would show the percentage with no movement.
    const auto code = key.getKeyCode();
    if (!key.getModifiers().isAnyModifierKeyDown()
        && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey
            || code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey))
        owner.showMacroReadout(macroIndex);
    return false;
}

void YinYengAudioProcessorEditor::bindMacroTextBoxes() {
    juce::Slider* macros[2] = { &yinMacro, &yangMacro };
    for (int i = 0; i < 2; ++i) {
        if (auto* label = sliderTextBox(*macros[i])) {
            label->onEditorShow = [this, i] { showMacroReadout(i); };
            label->onEditorHide = [this, i, label, slider = macros[i]] {
                showMacroReadout(i);
                // Otherwise focus stays on the box after it fades, with no focus ring on the knob.
                if (label->hasKeyboardFocus(true))
                    slider->grabKeyboardFocus();
            };
        }
    }
    updateMacroReadouts(false);
}

void YinYengAudioProcessorEditor::showMacroReadout(int macroIndex) {
    auto& slider = macroIndex == 0 ? yinMacro : yangMacro;
    if (!slider.isEnabled())
        return;
    macroReadoutFrames[static_cast<std::size_t>(macroIndex)] = readoutHoldFrames;
    if (auto* label = sliderTextBox(slider)) {
        label->setAlpha(1.0f);
        label->setInterceptsMouseClicks(true, true);
    }
}

void YinYengAudioProcessorEditor::updateMacroReadouts(bool advanceFade) {
    juce::Slider* macros[2] = { &yinMacro, &yangMacro };
    for (int i = 0; i < 2; ++i) {
        auto* label = sliderTextBox(*macros[i]);
        if (label == nullptr)
            continue;
        auto& frames = macroReadoutFrames[static_cast<std::size_t>(i)];
        if (macros[i]->getThumbBeingDragged() >= 0 || label->isBeingEdited())
            frames = readoutHoldFrames;
        else if (advanceFade && frames > 0)
            --frames;
        const auto alpha = juce::jlimit(0.0f, 1.0f,
                                        static_cast<float>(frames) / static_cast<float>(readoutFadeFrames));
        if (std::abs(label->getAlpha() - alpha) > 1.0e-4f)
            label->setAlpha(alpha);
        // Alpha hides the box but not its hit area, so at rest the clicks must reach the knob.
        label->setInterceptsMouseClicks(alpha > 0.0f, alpha > 0.0f);
    }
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
    slider.setDoubleClickReturnValue(true, 0.0);
    slider.getProperties().set("macroRole", macroRole);
    addAndMakeVisible(slider);
}

float YinYengAudioProcessorEditor::gwaeHalf() const {
    return juce::jlimit(14.0f, 24.0f, static_cast<float>(stageArea.getHeight()) * 0.06f);
}

std::array<juce::Point<float>, 4> YinYengAudioProcessorEditor::gwaeCorners() const {
    // The stage corners lie outside the taiji ellipse at every window shape, so the glyphs frame it.
    const auto area = stageArea.toFloat().reduced(gwaeHalf() * 1.2f);
    return { area.getTopLeft(), area.getTopRight(), area.getBottomRight(), area.getBottomLeft() };
}

juce::Font YinYengAudioProcessorEditor::captionFontFor(const Caption& caption) const {
    return caption.text == "YIN" || caption.text == "YANG"
        ? juce::Font(juce::FontOptions("Songti SC", "Black", caption.size))
        : lookAndFeel.captionFont(caption.size, true);
}

// Timer-driven because presets and automation change the toggle without a click.
void YinYengAudioProcessorEditor::syncLinkedYang() {
    const auto linked = linkKnob.getToggleState();
    yangMacro.setEnabled(!linked);
    // The stored YANG value stays put for unlinking; only the drawn knob follows YIN.
    const auto position = linked ? static_cast<float>(yinMacro.valueToProportionOfLength(yinMacro.getValue())) : -1.0f;
    if (position != lookAndFeel.getLinkedYangPosition()) {
        lookAndFeel.setLinkedYangPosition(position);
        yangMacro.repaint();
        repaintEmblem();
    }
}

double YinYengAudioProcessorEditor::audibleYang() const {
    return linkKnob.getToggleState() ? yinMacro.getValue() : yangMacro.getValue();
}

juce::Rectangle<float> YinYengAudioProcessorEditor::emblemBounds() const {
    const auto column = centreColumn.toFloat();
    const auto side = juce::jmin(column.getWidth() * 0.52f, column.getHeight() * 0.2f, 84.0f);
    // The upper gwae reach a quarter of the emblem above its edge.
    return juce::Rectangle<float>(column.getCentreX() - side * 0.5f, column.getY() + side * 0.25f, side, side);
}

juce::Rectangle<int> YinYengAudioProcessorEditor::balanceCaptionArea() const {
    // The lower gwae reach ~0.2 emblem-widths below the taiji edge, so the
    // caption steps under them.
    const auto emblem = emblemBounds();
    return juce::Rectangle<float>(static_cast<float>(centreColumn.getX()),
                                  emblem.getBottom() + 8.0f + emblem.getWidth() * 0.22f,
                                  static_cast<float>(centreColumn.getWidth()),
                                  15.0f).toNearestInt();
}

juce::Rectangle<int> YinYengAudioProcessorEditor::emblemRepaintArea() const {
    if (yinMacro.getBounds().isEmpty())
        return {};
    // Everything the editor paints from the macro values: the taiji field, which
    // overhangs the stage by 8% each way, the emblem inside it and the header stamp.
    return stageArea.expanded(0, stageArea.getHeight() * 8 / 100 + 1).getUnion(headerArea);
}

void YinYengAudioProcessorEditor::repaintEmblem() {
    const auto area = emblemRepaintArea();
    if (!area.isEmpty())
        repaint(area);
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
    skinSelector.addItemList({ "YIN YANG", "CELADON", "VERMILION", "MOONLIGHT", "TRIGRAM" }, 1);
    skinSelector.setSelectedId(static_cast<int>(lookAndFeel.getSkin()) + 1,
                               juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::applySkinFromSelector() {
    const auto selected = juce::jlimit(1, 5, skinSelector.getSelectedId());
    lookAndFeel.setSkin(static_cast<YinYengLookAndFeel::Skin>(selected - 1));
    // A skin is an editor-only preference, so it deliberately does not enter
    // APVTS state or alter the audio processor's parameter contract.
    compensationReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().porcelain);
    inputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yinTint);
    outputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yangTint);
    deltaReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().muted);
    for (auto* slider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim }) {
        slider->setTextBoxStyle(slider->getTextBoxPosition(), false,
                                slider->getTextBoxWidth(), slider->getTextBoxHeight());
        slider->updateText();
    }
    sendLookAndFeelChange();
    bindMacroTextBoxes();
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

    // About 6 Hz: numbers changing at the 30 Hz meter rate cannot be read.
    if (--levelReadoutTicks <= 0) {
        levelReadoutTicks = 5;
        const auto inDb = juce::Decibels::gainToDecibels(processor.getInputPeak(), -100.0f);
        const auto outDb = juce::Decibels::gainToDecibels(processor.getOutputPeak(), -100.0f);
        const auto dbText = [](float value) {
            return value <= -60.0f ? juce::String("-- dB") : juce::String(value, 1) + " dB";
        };
        inputReadout.setText("IN " + dbText(inDb), juce::dontSendNotification);
        outputReadout.setText("OUT " + dbText(outDb), juce::dontSendNotification);
        const auto delta = outDb - inDb;
        deltaReadout.setText(juce::String::fromUTF8("\xce\x94 ")
                                 + (inDb <= -60.0f || outDb <= -60.0f
                                        ? juce::String("-- dB")
                                        : (delta >= 0.0f ? "+" : "") + juce::String(delta, 1) + " dB"),
                             juce::dontSendNotification);
    }

    const auto db = processor.getAutoGainCompensationDb();
    const auto safe = std::isfinite(db) ? juce::jlimit(-24.0f, 24.0f, db) : 0.0f;
    compensationReadout.setText(juce::String("MATCH ") + (safe >= 0.0f ? "+" : "")
                                    + juce::String(safe, 1) + " dB",
                                juce::dontSendNotification);
    refreshPresetSelection();
    updateMacroReadouts(true);
    syncLinkedYang();
}

void YinYengAudioProcessorEditor::resized() {
    captions.clear();
    const auto bounds = getLocalBounds();
    const auto margin = 22;
    auto content = bounds.reduced(margin);

    headerArea = content.removeFromTop(58);
    content.removeFromTop(14);
    stripArea = content.removeFromBottom(96);
    content.removeFromBottom(14);
    stageArea = content;

    // Header: title on the left, preset and editor-only skin selectors on the right.
    auto header = headerArea;
    auto controlsArea = header.removeFromRight(juce::jmin(360, header.getWidth() / 2)).reduced(0, 14);
    auto skinArea = controlsArea.removeFromRight(juce::jmin(124, controlsArea.getWidth() / 3));
    controlsArea.removeFromRight(12);
    // High and slim enough to clear the taiji field, whose top reaches the header on tall windows.
    const auto selectorY = headerArea.getY() - 2;
    const auto selectorHeight = 28;
    auto presetArea = controlsArea.withY(selectorY).withHeight(selectorHeight);
    savePreset.setBounds(presetArea.removeFromRight(52));
    presetArea.removeFromRight(6);
    presetBrowser.setBounds(presetArea);
    skinSelector.setBounds(skinArea.withY(selectorY).withHeight(selectorHeight));
    captions.push_back({ "PRESET", { controlsArea.getX(), selectorY - 16,
                                     controlsArea.getWidth(), 16 }, 11.0f, false });
    captions.push_back({ "SKIN", { skinArea.getX(), selectorY - 16,
                                   skinArea.getWidth(), 16 }, 11.0f, false });

    // Stage: two macros either side of a column holding the emblem, LINK and the meters.
    const auto columnWidth = juce::jlimit(132, 160, bounds.getWidth() * 16 / 100);
    const auto topCaptionHeight = 28;
    const auto bottomCaptionHeight = 28;
    const auto captionSpan = topCaptionHeight + bottomCaptionHeight;
    const auto usable = stageArea.getWidth() - columnWidth;
    // 85% of the available side keeps the captions inside the taiji field drawn behind the stage.
    const auto macroSide = juce::jmax(120, juce::jmin(usable / 2, stageArea.getHeight() - captionSpan) * 85 / 100);
    const auto slack = juce::jmax(0, usable - macroSide * 2);
    const auto macroY = stageArea.getY() + topCaptionHeight
                      + juce::jmax(0, (stageArea.getHeight() - captionSpan - macroSide) / 2);
    const auto yinX = stageArea.getX() + slack / 2;
    const auto yangX = stageArea.getRight() - slack / 2 - macroSide;

    yinMacro.setBounds(yinX, macroY, macroSide, macroSide);
    yangMacro.setBounds(yangX, macroY, macroSide, macroSide);
    centreColumn = stageArea.withSizeKeepingCentre(columnWidth, stageArea.getHeight());
    const auto columnCentre = centreColumn.getCentreX();

    // LINK steps under the BALANCE caption; on top of the emblem it hid the seal.
    // Wide enough for the lamp plus the LINK caption; 48 px truncated it.
    linkKnob.setBounds(columnCentre - 33, balanceCaptionArea().getBottom() + 6, 66, 26);

    // Meters side by side with the shared dB scale between them, numbers underneath.
    const auto meterWidth = 22;
    const auto scaleWidth = 36;
    auto levels = centreColumn.withTop(linkKnob.getBottom() + 8);
    deltaReadout.setBounds(levels.removeFromBottom(16));
    auto readouts = levels.removeFromBottom(20);
    inputReadout.setBounds(readouts.removeFromLeft(readouts.getWidth() / 2));
    outputReadout.setBounds(readouts);
    levels.removeFromBottom(4);
    const auto levelCaptions = levels.removeFromTop(14);
    inputMeter.setBounds(columnCentre - scaleWidth / 2 - meterWidth, levels.getY(), meterWidth, levels.getHeight());
    outputMeter.setBounds(columnCentre + scaleWidth / 2, levels.getY(), meterWidth, levels.getHeight());

    captions.push_back({ "YIN", { yinX, macroY - topCaptionHeight, macroSide, topCaptionHeight }, 24.0f, true });
    captions.push_back({ "YANG", { yangX, macroY - topCaptionHeight, macroSide, topCaptionHeight }, 24.0f, true });
    captions.push_back({ "ODD HARMONICS", { yinX, macroY + macroSide + 5, macroSide, 22 }, 14.0f, true });
    captions.push_back({ "EVEN HARMONICS", { yangX, macroY + macroSide + 5, macroSide, 22 }, 14.0f, true });
    captions.push_back({ "IN", levelCaptions.withX(inputMeter.getX() - 6).withWidth(meterWidth + 12), 11.0f, true });
    captions.push_back({ "OUT", levelCaptions.withX(outputMeter.getX() - 6).withWidth(meterWidth + 12), 11.0f, true });

    // Utility strip.
    auto strip = stripArea;
    strip.removeFromTop(10);
    const auto rotarySide = 76;
    const auto smallGap = 14;
    auto left = strip.removeFromLeft(rotarySide * 3 + smallGap * 2);
    const char* trimIds[] = { "INPUT", "MIX", "OUTPUT" };
    juce::Slider* trims[] = { &inputTrim, &mix, &outputTrim };
    for (int i = 0; i < 3; ++i) {
        auto cell = left.removeFromLeft(rotarySide);
        if (i < 2)
            left.removeFromLeft(smallGap);
        captions.push_back({ trimIds[i], { cell.getX() - 6, cell.getY(), cell.getWidth() + 12, 15 }, 11.0f, true });
        trims[i]->setTextBoxStyle(juce::Slider::TextBoxBelow, false, cell.getWidth() + 12, 20);
        trims[i]->setBounds(cell.withTrimmedTop(17).expanded(6, 0));
    }

    auto right = strip.removeFromRight(juce::jmin(strip.getWidth() - 24, 680));
    const auto rowHeight = 30;
    const auto rowY = right.getCentreY() - rowHeight / 2;
    auto row = juce::Rectangle<int>(right.getX(), rowY, right.getWidth(), rowHeight);

    const auto readoutWidth = juce::jlimit(120, 160, row.getWidth() / 4);
    compensationReadout.setBounds(row.removeFromRight(readoutWidth));
    row.removeFromRight(smallGap);
    const auto qualityWidth = juce::jlimit(108, 140, row.getWidth() / 3);
    quality.setBounds(row.removeFromRight(qualityWidth));
    row.removeFromRight(smallGap);
    captions.push_back({ "QUALITY", { quality.getX(), quality.getY() - 17, quality.getWidth(), 15 }, 11.0f, false });

    // Equal pills keep every caption; when they get too narrow AUTO GAIN
    // collapses to its lamp so ANALOG and BYPASS stay readable.
    const auto evenWidth = (row.getWidth() - smallGap * 2) / 3;
    const auto autoGainWidth = evenWidth >= 96 ? juce::jmin(118, evenWidth) : rowHeight;
    const auto toggleWidth = juce::jmin(118, (row.getWidth() - smallGap * 2 - autoGainWidth) / 2);
    bypass.setBounds(row.removeFromRight(toggleWidth));
    row.removeFromRight(smallGap);
    analogFinish.setBounds(row.removeFromRight(toggleWidth));
    row.removeFromRight(smallGap);
    autoGain.setBounds(row.removeFromRight(autoGainWidth));
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    const auto bounds = getLocalBounds().toFloat();

    juce::ColourGradient backdrop(palette.slate.brighter(0.04f), bounds.getCentreX(), bounds.getY(),
                                  palette.ink, bounds.getCentreX(), bounds.getBottom(), false);
    g.setGradientFill(backdrop);
    g.fillRect(bounds);

    // A restrained lacquer-like vignette gives the flat vector surface a more
    // tactile, premium instrument feel without introducing image assets.
    juce::ColourGradient sheen(palette.antiqueGold.withAlpha(0.10f), bounds.getX(), bounds.getY(),
                               juce::Colours::transparentBlack, bounds.getRight() * 0.72f,
                               bounds.getBottom() * 0.42f, true);
    g.setGradientFill(sheen);
    g.fillRect(bounds);

    // The stage is a stretched taiji: ink and paper flow through one S-curve,
    // while the two macro controls act as the opposing poles.  The opacity is
    // intentionally restrained so the mark reads as a product signature rather
    // than a decorative background image.
    if (!stageArea.isEmpty()) {
        const auto stage = stageArea.toFloat();
        const auto field = stage.withHeight(stage.getHeight() * 1.16f).withCentre(stage.getCentre());
        const auto yinValue = static_cast<float>(yinMacro.getValue());
        const auto yangValue = static_cast<float>(audibleYang());
        drawTaijiField(g, field, juce::MathConstants<float>::halfPi, palette, yinValue, yangValue);
    }

    // Soft polar glows behind each macro, coloured by their harmonic family.
    if (!yinMacro.getBounds().isEmpty()) {
        const auto glow = [&g](juce::Rectangle<int> area, juce::Colour colour) {
            const auto centre = area.toFloat().getCentre();
            const auto radius = area.getWidth() * 0.95f;
            juce::ColourGradient halo(colour.withAlpha(0.16f), centre.x, centre.y,
                                      juce::Colours::transparentBlack, centre.x + radius, centre.y, true);
            g.setGradientFill(halo);
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        };
        glow(yinMacro.getBounds(), palette.yinTint);
        glow(yangMacro.getBounds(), palette.yangTint);
    }

    // Header identity: the wordmark is locked to a small taiji stamp so the
    // reference is present even when the editor is collapsed to its minimum.
    auto header = headerArea;
    const auto stamp = juce::Rectangle<float>(34.0f, 34.0f)
                           .withCentre({ header.getX() + 18.0f, header.getCentreY() - 1.0f });
        drawTaiji(g, stamp, juce::MathConstants<float>::halfPi, palette,
                  static_cast<float>(yinMacro.getValue()), static_cast<float>(audibleYang()));

    g.setColour(palette.porcelain);
    g.setFont(lookAndFeel.titleFont(30.0f, true));
    g.drawFittedText("YIN & YENG", header.withTrimmedLeft(48),
                     juce::Justification::centredLeft, 1);


    // Central taiji emblem between the two macros. This is the live balance
    // seal; the watermark is its larger, structural echo.
    if (!yinMacro.getBounds().isEmpty()) {
        const auto emblem = emblemBounds();
        const auto side = emblem.getWidth();
        // Geon-gon-gam-ri, laid out as on the Taegukgi: geon upper left, gam
        // upper right, ri lower left, gon lower right, each turned to face the
        // centre. The stage corners carry them as a faint frame for the whole
        // instrument and the emblem carries them small, so the taiji at the
        // centre reads as the heart of one composition.
        struct Gwae { const char* bits; float angle; }; // angle in turns of pi, clockwise from up
        static const Gwae gwae[4] = { { "111", -0.25f }, { "010", 0.25f },
                                      { "000", 0.75f }, { "101", -0.75f } };
        {
            const auto glyphHalf = gwaeHalf();
            const auto corners = gwaeCorners();
            // Raised gilt bars: drop shadow, lit upper edge, then a metal face lit from the top left.
            for (int i = 0; i < 4; ++i) {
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

        // A soft aura lifts the emblem off the stage like a lit altar piece.
        juce::ColourGradient aura(palette.antiqueGold.withAlpha(0.22f), emblem.getCentreX(), emblem.getCentreY(),
                                  palette.antiqueGold.withAlpha(0.0f), emblem.getCentreX() + side * 1.05f,
                                  emblem.getCentreY(), true);
        g.setGradientFill(aura);
        g.fillEllipse(emblem.expanded(side * 0.55f));

        const auto balance = static_cast<float>(audibleYang() - yinMacro.getValue());
        drawTaiji(g, emblem, balance * juce::MathConstants<float>::pi * 0.5f, palette,
                 static_cast<float>(yinMacro.getValue()), static_cast<float>(audibleYang()));

        const auto ringRadius = emblem.getWidth() * 0.70f;
        for (const auto& item : gwae) {
            const auto a = item.angle * juce::MathConstants<float>::pi;
            const auto pos = emblem.getCentre() + juce::Point<float>(std::sin(a), -std::cos(a)) * ringRadius;
            g.setColour(palette.porcelain.withAlpha(0.85f));
            g.fillPath(trigramGlyph(emblem.getWidth() * 0.075f, item.bits),
                       juce::AffineTransform::rotation(a).translated(pos));
        }

        g.setColour(palette.muted.withAlpha(0.7f));
        g.setFont(lookAndFeel.captionFont(11.0f, true));
        g.drawFittedText("BALANCE", balanceCaptionArea(), juce::Justification::centred, 1);

        // Shared dB scale between the two meters, on the meters' own mapping.
        g.setFont(lookAndFeel.captionFont(10.0f, false));
        for (const auto db : { 0, -12, -24, -36, -48, -60 }) {
            const auto y = static_cast<float>(inputMeter.getY()) + inputMeter.yForDb(static_cast<float>(db));
            g.drawText(juce::String(db),
                       juce::Rectangle<float>(static_cast<float>(inputMeter.getRight()), y - 7.0f,
                                              static_cast<float>(outputMeter.getX() - inputMeter.getRight()), 14.0f),
                       juce::Justification::centred, false);
        }
    }

    for (const auto& caption : captions) {
        auto captionColour = palette.muted;
        if (caption.text.startsWith("YIN") || caption.text == "ODD HARMONICS" || caption.text == "IN")
            captionColour = palette.yinTint.withAlpha(caption.text == "ODD HARMONICS" ? 0.82f : 0.90f);
        else if (caption.text.startsWith("YANG") || caption.text == "EVEN HARMONICS" || caption.text == "OUT")
            captionColour = palette.yangTint.withAlpha(caption.text == "EVEN HARMONICS" ? 0.84f : 0.92f);
        g.setColour(captionColour);
        g.setFont(captionFontFor(caption));
        g.drawFittedText(caption.text, caption.area,
                         caption.centred ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
