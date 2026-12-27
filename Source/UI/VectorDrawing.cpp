#include "Drawing.h"

namespace yinyeng::ui {
void drawVerticalText(juce::Graphics& g, const juce::String& text, juce::Point<float> centre, float cell) {
    auto y = centre.y - cell * static_cast<float>(text.length()) * 0.5f;
    for (int i = 0; i < text.length(); ++i, y += cell)
        g.drawText(text.substring(i, i + 1), juce::Rectangle<float>(centre.x - cell, y, cell * 2.0f, cell),
                   juce::Justification::centred, false);
}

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

void drawTaiji(juce::Graphics& g, juce::Rectangle<float> area, float rotation,
               const YinYengPalette& palette, float yinLevel, float yangLevel) {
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
    g.setColour(palette.backdropBottom.darker(0.35f).withAlpha(0.12f + 0.025f * yin01));
    g.fillPath(light, transform);
}
} // namespace yinyeng::ui
