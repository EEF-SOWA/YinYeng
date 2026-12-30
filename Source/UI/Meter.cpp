#include "Meter.h"
#include "LookAndFeel.h"

#include <cmath>

YinYengMeter::YinYengMeter(bool isOutput) {
    // The output flag is kept for the constructor contract; both meters share the neutral fill.
    juce::ignoreUnused(isOutput);
    setInterceptsMouseClicks(true, false);
}

void YinYengMeter::clearPeakAndClip() noexcept {
    if (clipFrames == 0 && juce::exactlyEqual(hold, level))
        return;
    hold = level;
    clipFrames = 0;
    repaint();
}

void YinYengMeter::mouseDown(const juce::MouseEvent&) {
    clearPeakAndClip();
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

float YinYengMeter::yForDb(float db, int height) noexcept {
    return static_cast<float>(height) - innerInset
         - (static_cast<float>(height) - innerInset * 2.0f) * (db + 60.0f) / 72.0f;
}

void YinYengMeter::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    const auto* yyLookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&getLookAndFeel());
    const auto& palette = yyLookAndFeel != nullptr ? yyLookAndFeel->getPalette() : yinyeng::ui::defaultPalette();
    // IN and OUT share one neutral warm-hanji fill; only the > 0 dBFS cells turn vermilion.
    const auto fill = palette.meterFill;
    const auto track = palette.meterTrack;

    // Deep recessed meter well with a 45-degree shadow/catchlight rim.
    g.setColour(palette.surfaceWell);
    g.fillRoundedRectangle(bounds, 2.0f);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 2.0f, 1.0f);

    const auto inner = bounds.reduced(innerInset);
    const auto zero = 60.0f / 72.0f;
    const auto levelY = inner.getBottom() - inner.getHeight() * level;
    const auto zeroY = inner.getBottom() - inner.getHeight() * zero;

    // Neutral recessed meter bed.
    g.setColour(track);
    g.fillRoundedRectangle(inner, 1.0f);

    if (level > 0.0005f) {
        g.setColour(fill);
        g.fillRoundedRectangle(inner.withTop(juce::jmax(levelY, zeroY)), 1.0f);
        if (level > zero) {
            g.setColour(palette.alert);
            g.fillRect(juce::Rectangle<float>(inner.getX(), levelY, inner.getWidth(), zeroY - levelY));
        }
    }

    // Horizontal LED-ladder segmentation grooves across the meter well (batched into one rect list).
    g.setColour(palette.surfaceWell.withAlpha(0.78f));
    const auto step = inner.getHeight() / static_cast<float>(cells);
    juce::RectangleList<float> grooves;
    grooves.ensureStorageAllocated(cells - 1);
    for (int i = 1; i < cells; ++i) {
        const auto sy = inner.getY() + step * static_cast<float>(i);
        grooves.addWithoutMerging({ inner.getX(), sy, inner.getWidth(), 1.0f });
    }
    g.fillRectList(grooves);

    // Resting 0 dBFS reference line inside the well; the editor paints the continuing gilt hairline across the scale.
    g.setColour(palette.giltRule);
    g.fillRect(inner.getX(), zeroY - 0.5f, inner.getWidth(), 1.0f);

    // Top clip indicator cap (resting vermilion ~1 s after the last peak above 0 dBFS).
    const auto clipCap = juce::Rectangle<float>(inner.getX(), inner.getY(), inner.getWidth(), 3.0f);
    g.setColour(isClipping() ? palette.alert : palette.alert.withAlpha(0.22f));
    g.fillRoundedRectangle(clipCap, 0.5f);

    if (hold > 0.01f) {
        const auto y = inner.getBottom() - inner.getHeight() * hold;
        g.setColour(palette.text.withAlpha(0.90f));
        g.fillRect(juce::Rectangle<float>(inner.getX(), y - 1.0f, inner.getWidth(), 2.0f));
    }
}
