#pragma once

#include "LookAndFeel.h"

// Internal to the editor sources; not part of what PluginEditor.h exposes.
namespace yinyeng::ui {
YinYengPalette paletteFor(YinYengLookAndFeel::Skin skin);

// JUCE lays text out horizontally only, so a column is one centred cell per character.
void drawVerticalText(juce::Graphics& g, const juce::String& text, juce::Point<float> centre, float cell);

// One bagua trigram centred at the origin: three horizontal yao strokes.
// bits[2] is the top line (build.py draws reversed(bits) top-down); '1' is a
// solid yang stroke, '0' two broken yin halves.
juce::Path trigramGlyph(float half, const char* bits);

// The yin comma-half of a taiji glyph, centred at the origin with radius r.
// Shared by the central emblem and every macro dial face so the whole stage
// reads as fragments of one taiji rather than a logo plus unrelated knobs.
juce::Path buildYinComma(float r);

// Central taiji emblem, drawn purely with paths. yinLevel/yangLevel gently
// brighten each eye so the glyph visibly answers to the live macro values,
// not just a static rotation snapshot.
void drawTaiji(juce::Graphics& g, juce::Rectangle<float> area, float rotation,
               const YinYengPalette& palette, float yinLevel = 0.0f, float yangLevel = 0.0f);

// A very large, low-contrast taiji field sits behind the controls.  It is
// deliberately stretched in the horizontal direction inside this helper:
// the two macro faces become the two opposing poles of one continuous mark,
// instead of two generic knobs with a logo placed between them.
void drawTaijiField(juce::Graphics& g, juce::Rectangle<float> area, float rotation,
                    const YinYengPalette& palette, float yinLevel, float yangLevel);

// Skirt, recess and cap radii as fractions of the dial radius; the renderer
// and the overlays drawn on top must agree on them.
struct KnobRadii { float skirt, recess, cap; };
KnobRadii knobRadii(float radius, bool macro) noexcept;

juce::Image renderKnobBody(int pixels, int role, const YinYengPalette& palette);

// Forged wrought-iron rod anchored at the pivot (0, 0) with a domed rivet cap
// covering the root; rotated screen light keeps the highlight fixed on screen.
juce::Image renderIronRod(float rodLen, float rRoot, float rTip, float rivetR,
                          float angle, bool onDarkCap, const YinYengPalette& palette);
} // namespace yinyeng::ui
