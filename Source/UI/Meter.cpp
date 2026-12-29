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
    return static_cast<float>(height) - 2.0f
         - (static_cast<float>(height) - 4.0f) * (db + 60.0f) / 72.0f;
}

void YinYengMeter::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    const auto* yyLookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&getLookAndFeel());
    const auto& palette = yyLookAndFeel != nullptr ? yyLookAndFeel->getPalette() : yinyeng::ui::defaultPalette();
    const auto accent = output ? palette.yang : palette.yin;
    const auto track = output ? palette.yangTrack : palette.yinTrack;

    g.setColour(palette.control);
    g.fillRoundedRectangle(bounds, 3.0f);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.0f);

    const auto inner = bounds.reduced(2.5f);
    const auto zero = 60.0f / 72.0f;
    const auto levelY = inner.getBottom() - inner.getHeight() * level;
    const auto zeroY = inner.getBottom() - inner.getHeight() * zero;

    g.setColour(track);
    g.fillRoundedRectangle(inner.withTop(levelY), 1.5f);
    if (level > 0.0005f) {
        g.setColour(accent);
        g.fillRoundedRectangle(inner.withTop(juce::jmax(levelY, zeroY)), 1.5f);
        if (level > zero) {
            g.setColour(palette.alert);
            g.fillRect(juce::Rectangle<float>(inner.getX(), levelY, inner.getWidth(), zeroY - levelY));
        }
    }
    if (isClipping()) {
        g.setColour(palette.alert);
        g.fillRect(juce::Rectangle<float>(inner.getX() - 1.0f, inner.getY() - 1.0f, inner.getWidth() + 2.0f, 2.0f));
    }
    if (hold > 0.01f) {
        const auto y = inner.getBottom() - inner.getHeight() * hold;
        g.setColour(palette.text.withAlpha(0.85f));
        g.fillRect(juce::Rectangle<float>(inner.getX(), y - 1.0f, inner.getWidth(), 2.0f));
    }
}
