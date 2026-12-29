#include "Meter.h"
#include "LookAndFeel.h"

#include <cmath>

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
    const auto previousLevel = level;
    const auto previousHold = hold;
    const auto wasClipping = isClipping();
    clipFrames = safe >= 1.0f ? clipHoldFrames : juce::jmax(0, clipFrames - 1);
    level = normalised > level ? normalised : level * 0.82f + normalised * 0.18f;
    // A tenth of a cell is too little to see, and the exponential tail would otherwise repaint for seconds.
    if (std::abs(level - normalised) < 0.1f / cells)
        level = normalised;
    hold = normalised > hold ? normalised : juce::jmax(normalised, hold - 0.012f);
    if (!juce::exactlyEqual(level, previousLevel) || !juce::exactlyEqual(hold, previousHold)
        || isClipping() != wasClipping)
        repaint();
}

float YinYengMeter::yForDb(float db) const noexcept {
    return yForDb(db, getHeight());
}

float YinYengMeter::yForDb(float db, int height) noexcept {
    return static_cast<float>(height) - innerInset
         - (static_cast<float>(height) - innerInset * 2.0f) * (db + 60.0f) / 72.0f;
}

void YinYengMeter::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    const auto* yyLookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&getLookAndFeel());
    const auto& palette = yyLookAndFeel != nullptr ? yyLookAndFeel->getPalette() : yinyeng::ui::defaultPalette();
    const auto accent = output ? palette.yang : palette.yin;
    const auto track = output ? palette.yangTrack : palette.yinTrack;

    // Deep recessed meter well with 45-degree shadow/catchlight rim.
    g.setColour(palette.surfaceWell);
    g.fillRoundedRectangle(bounds, 3.0f);
    g.setGradientFill(juce::ColourGradient(palette.shadow.withAlpha(0.75f), bounds.getTopLeft(),
                                           palette.hairlineStrong.withAlpha(0.32f), bounds.getBottomRight(), false));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.0f);

    const auto inner = bounds.reduced(innerInset);
    const auto zero = 60.0f / 72.0f;
    const auto levelY = inner.getBottom() - inner.getHeight() * level;
    const auto zeroY = inner.getBottom() - inner.getHeight() * zero;

    // Subtle unlit LED track bed + dedicated 0 dBFS reference hairline.
    g.setColour(track.withAlpha(0.45f));
    g.fillRoundedRectangle(inner, 1.5f);

    if (level > 0.0005f) {
        g.setGradientFill(juce::ColourGradient(accent, inner.getX(), zeroY,
                                               accent.darker(0.35f), inner.getX(), inner.getBottom(), false));
        g.fillRoundedRectangle(inner.withTop(juce::jmax(levelY, zeroY)), 1.5f);
        if (level > zero) {
            g.setColour(palette.alert);
            g.fillRect(juce::Rectangle<float>(inner.getX(), levelY, inner.getWidth(), zeroY - levelY));
        }
    }

    // Fine horizontal LED-ladder segmentation grooves across the meter well.
    g.setColour(palette.surfaceWell.withAlpha(0.72f));
    const auto step = inner.getHeight() / static_cast<float>(cells);
    for (int i = 1; i < cells; ++i) {
        const auto sy = inner.getY() + step * static_cast<float>(i);
        g.fillRect(inner.getX(), sy, inner.getWidth(), 1.0f);
    }

    // Crisp 0 dBFS threshold line inside the well.
    g.setColour(palette.hairlineStrong.withAlpha(0.65f));
    g.fillRect(inner.getX(), zeroY - 0.5f, inner.getWidth(), 1.0f);

    // Top clip indicator cap (dim red at rest, glowing vermilion while clipping).
    const auto clipCap = juce::Rectangle<float>(inner.getX(), inner.getY(), inner.getWidth(), 3.0f);
    g.setColour(isClipping() ? palette.alert : palette.alert.withAlpha(0.18f));
    g.fillRoundedRectangle(clipCap, 1.0f);

    if (hold > 0.01f) {
        const auto y = inner.getBottom() - inner.getHeight() * hold;
        g.setColour(palette.text.withAlpha(0.90f));
        g.fillRect(juce::Rectangle<float>(inner.getX(), y - 1.0f, inner.getWidth(), 2.0f));
    }
}
