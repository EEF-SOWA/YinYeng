#pragma once

#include "Palette.h"

#include <array>

// Vector-only look and feel for the Yin & Yeng editor. Every control is drawn
// with paths and gradients so the plug-in ships without image assets.
class YinYengLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    enum class Skin {
        kilnPaper = 0,
        yinYang,
        cryoMagma,
        lacquer
    };

    YinYengLookAndFeel();

    void setSkin(Skin skin);
    Skin getSkin() const noexcept { return skin; }
    const YinYengPalette& getPalette() const noexcept { return palette; }
    // Dial position the YANG knob draws while linked, or negative for its own value.
    void setLinkedYangPosition(float position) noexcept { linkedYangPosition = position; }
    float getLinkedYangPosition() const noexcept { return linkedYangPosition; }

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

    // Room the pill leaves for its caption, right of the lamp.
    static juce::Rectangle<float> toggleTextArea(const juce::ToggleButton&);

    // House face for every skin: the bundled Shippori Mincho, tracked for captions.
    juce::Font captionFont(float size, bool bold = false) const;
    juce::Font titleFont(float size, bool bold = false) const;

    static constexpr int macroNone = 0;
    static constexpr int macroYin = 1;
    static constexpr int macroYang = 2;

private:
    void applyPalette();

    // Created once per editor: captionFont and titleFont run inside paint.
    juce::Typeface::Ptr regularFace;
    juce::Typeface::Ptr semiBoldFace;

    Skin skin = Skin::kilnPaper;
    YinYengPalette palette;
    float linkedYangPosition = -1.0f;

    // Pre-rendered knob bodies, one per macro role, rebuilt when size or skin change.
    struct KnobMaterial {
        juce::Image body;
        int pixels = 0;
        Skin skin = Skin::kilnPaper;
    };
    std::array<KnobMaterial, 3> knobMaterials;

    // Cached forged iron rod renders, one slot per rotary control.
    struct RodMaterial {
        const juce::Slider* slider = nullptr;
        juce::Image image;
        float rodLen = 0.0f;
        float rRoot = 0.0f;
        float rTip = 0.0f;
        float rivetR = 0.0f;
        float angle = 0.0f;
        bool onDarkCap = false;
        Skin skin = Skin::kilnPaper;
    };
    std::array<RodMaterial, 8> rodMaterials;
    std::size_t nextRodSlot = 0;
};
