#pragma once

#include "Tokens.h"

#include "Palette.h"

#include <array>

// Vector-only look and feel for the Yin & Yeng editor. Every control is drawn
// flat with paths, lines and arcs so the plug-in ships without image assets.
class YinYengLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    YinYengLookAndFeel();
    void setMetrics(const yinyeng::ui::tokens::Metrics& sizes) noexcept { metrics = &sizes; }
    const auto& getMetrics() const noexcept { return *metrics; }

    const YinYengPalette& getPalette() const noexcept { return palette; }
    // Cached 64x64 linear gradient texture (16 KiB) replacing the 4.6 ms full-frame CGGradient.
    const juce::Image& getBackdropTile() const;
    // Cached dashed dry-wave path for HarmonicPreview so knob drags skip dash tessellation.
    const juce::Path& getCachedDryWavePath(juce::Rectangle<float> plotArea,
                                           const std::array<float, 64>& dryWave) const;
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
    juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Font getLabelFont(juce::Label&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& sectionName) override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;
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
    const yinyeng::ui::tokens::Metrics* metrics = &yinyeng::ui::tokens::small;
    struct MacroDiscCache {
        juce::Image image;
        int physW = 0;
        int physH = 0;
        float side = 0.0f;
        float relCentreX = 0.0f;
        float relCentreY = 0.0f;
        bool hovered = false;
    };

    void applyPalette();

    juce::Typeface::Ptr mediumFace;
    juce::Typeface::Ptr semiBoldFace;
    juce::Typeface::Ptr wordmarkFace;

    YinYengPalette palette = yinyeng::ui::defaultPalette();
    mutable juce::Image backdropTile;
    mutable std::array<MacroDiscCache, 2> macroDiscCaches;
    mutable juce::Rectangle<float> cachedDryPlotArea;
    mutable juce::Path cachedDryWavePath;
    float linkedYangPosition = -1.0f;
    bool bypassed = false;
};
