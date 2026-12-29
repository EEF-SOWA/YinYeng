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
    const auto unlit = yyLookAndFeel != nullptr
        ? (output ? yyLookAndFeel->getPalette().yangTrack : yyLookAndFeel->getPalette().yinTrack)
        : porcelain.withAlpha(0.2f);
    const auto clip = yyLookAndFeel != nullptr ? yyLookAndFeel->getPalette().vermilion : porcelain;
    const auto row = inner.getHeight() / cells;
    const auto bar = row * 0.30f;
    const auto gap = inner.getWidth() * 0.075f;
    for (int i = 0; i < cells; ++i) {
        const auto y = inner.getBottom() - (i + 1) * row + (row - bar) * 0.5f;
        const auto aboveZero = i >= cells * 60 / 72;
        if (static_cast<float>(i) / cells < level || (aboveZero && isClipping())) {
            g.setColour(aboveZero ? clip : accent);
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
