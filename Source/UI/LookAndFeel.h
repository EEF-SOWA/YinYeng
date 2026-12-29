#pragma once

#include "Palette.h"

// Vector-only look and feel for the Yin & Yeng editor. Every control is drawn
// flat with paths, lines and arcs so the plug-in ships without image assets.
class YinYengLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    YinYengLookAndFeel();

    const YinYengPalette& getPalette() const noexcept { return palette; }
    // Dial position the YANG knob draws while linked, or negative for its own value.
    void setLinkedYangPosition(float position) noexcept { linkedYangPosition = position; }
    float getLinkedYangPosition() const noexcept { return linkedYangPosition; }
    // Global bypass dims the stage dials consistently with the painted BYPASSED state.
    void setBypassed(bool shouldDim) noexcept { bypassed = shouldDim; }
    bool isBypassed() const noexcept { return bypassed; }

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool,
                      int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void drawComboBoxTextWhenNothingSelected(juce::Graphics&, juce::ComboBox&, juce::Label&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Font getLabelFont(juce::Label&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& sectionName) override;
    void drawCornerResizer(juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;

    // Room the keycap leaves for its caption, right of the lamp.
    static juce::Rectangle<float> toggleTextArea(const juce::ToggleButton&);

    // UI face: bundled Barlow. Small text takes Medium so hairlines stay legible.
    juce::Font captionFont(float size, bool bold = false) const;
    // Brand face: bundled Shippori Mincho SemiBold, reachable glyphs only:
    // printable ASCII plus 陰 陽 奇 偶 逆 鱗.
    juce::Font wordmarkFont(float size) const;

    static constexpr int macroNone = 0;
    static constexpr int macroYin = 1;
    static constexpr int macroYang = 2;

private:
    void applyPalette();

    juce::Typeface::Ptr mediumFace;
    juce::Typeface::Ptr semiBoldFace;
    juce::Typeface::Ptr wordmarkFace;

    YinYengPalette palette = yinyeng::ui::defaultPalette();
    float linkedYangPosition = -1.0f;
    bool bypassed = false;
};
