#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

#include <array>
#include <map>
#include <memory>
#include <vector>

struct YinYengPalette {
    juce::Colour ink;
    juce::Colour slate;
    juce::Colour porcelain;
    juce::Colour muted;
    juce::Colour yinTint;
    juce::Colour yangTint;
    juce::Colour yangPaper;
    juce::Colour hairline;
    juce::Colour vermilion;
    juce::Colour antiqueGold;
    juce::Colour yinTrack;
    juce::Colour yangTrack;
    juce::Colour yinPanelTop;
    juce::Colour yinPanelBottom;
    juce::Colour toggleLampOff;
};

// Vector-only look and feel for the Yin & Yeng editor. Every control is drawn
// with paths and gradients so the plug-in ships without image assets.
class YinYengLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    enum class Skin {
        jade = 0,
        celadon,
        vermilion,
        moonlight,
        trigram
    };

    YinYengLookAndFeel();

    void setSkin(Skin skin);
    Skin getSkin() const noexcept { return skin; }
    const YinYengPalette& getPalette() const noexcept { return palette; }

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool,
                      int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Font getLabelFont(juce::Label&) override;

    // Skin-scoped faces: trigram uses Optima for captions and Didot for the
    // wordmark; every other skin keeps the default JUCE typeface.
    juce::Font captionFont(float size, bool bold = false) const;
    juce::Font titleFont(float size, bool bold = false) const;

    static constexpr int macroNone = 0;
    static constexpr int macroYin = 1;
    static constexpr int macroYang = 2;

private:
    void applyPalette();
    // Pre-rendered static knob layers (shadow, skirt, cap) keyed by role,
    // radius and pixel scale. Cleared on skin change.
    juce::Image knobBody(int role, float radius, float scale);
    std::map<juce::String, juce::Image> knobBodyCache;

    Skin skin = Skin::jade;
    YinYengPalette palette;
};

// Slim vertical level meter with a slow-falling peak marker.
class YinYengMeter final : public juce::Component {
public:
    explicit YinYengMeter(bool isOutput);
    void setLevel(float linearPeak) noexcept;
    void paint(juce::Graphics&) override;

private:
    bool output = false;
    float level = 0.0f;
    float hold = 0.0f;
};

struct EditorTestAccess;

class YinYengAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                          private juce::Timer {
public:
    explicit YinYengAudioProcessorEditor(YinYengAudioProcessor&);
    ~YinYengAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    friend struct EditorTestAccess;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Caption {
        juce::String text;
        juce::Rectangle<int> area;
        float size = 12.0f;
        bool centred = true;
    };

    void timerCallback() override;
    void paintStaticLayer(juce::Graphics&);
    // Above roughly 136 kHz host rate the oversampling stage cap collapses
    // Normal and High onto the same path, so the combo must not imply a
    // difference that is not there. Called from the refresh timer; the cached
    // rate/stage pair keeps it a no-op unless the host rate actually changed.
    void refreshQualityTierLabels();
    void syncKnobMotion();
    void advanceKnobMotion(double elapsedSeconds);
    bool isKnobMotionActive() const;
    static float shownValue(juce::Slider&);
    void configureRotary(juce::Slider&, const juce::String& componentId, const juce::String& title,
                         const juce::String& tooltip, int macroRole);
    void buildPresetBrowser();
    void buildSkinSelector();
    void refreshPresetSelection();
    void promptSaveUserPreset();
    void applySkinFromSelector();
    juce::Rectangle<int> emblemRepaintArea() const;
    void repaintEmblem();

    YinYengAudioProcessor& processor;
    YinYengLookAndFeel lookAndFeel;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    juce::Slider yinMacro;
    juce::Slider yangMacro;
    juce::Slider inputTrim;
    juce::Slider mix;
    juce::Slider outputTrim;
    juce::ComboBox quality;
    juce::ToggleButton analogFinish { "ANALOG FINISH" };
    juce::ComboBox presetBrowser;
    juce::TextButton savePreset { "SAVE" };
    juce::ComboBox skinSelector;
    juce::ToggleButton autoGain { "AUTO GAIN" };
    juce::ToggleButton bypass { "BYPASS" };
    juce::ToggleButton linkKnob { "LINK" };
    juce::Label compensationReadout;
    YinYengMeter inputMeter { false };
    YinYengMeter outputMeter { true };

    std::unique_ptr<SliderAttachment> yinAttachment;
    std::unique_ptr<SliderAttachment> yangAttachment;
    std::unique_ptr<SliderAttachment> inputAttachment;
    std::unique_ptr<SliderAttachment> mixAttachment;
    std::unique_ptr<SliderAttachment> outputAttachment;
    std::unique_ptr<ComboBoxAttachment> qualityAttachment;
    std::unique_ptr<ButtonAttachment> autoGainAttachment;
    std::unique_ptr<ButtonAttachment> analogFinishAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ButtonAttachment> linkAttachment;

    std::vector<Caption> captions;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<int> stageArea;
    juce::Rectangle<int> stripArea;
    juce::Rectangle<int> yinModule;
    juce::Rectangle<int> yangModule;
    juce::Rectangle<int> centreColumn;
    juce::Rectangle<int> emblemBox;
    juce::Rectangle<int> trimModule;
    juce::Rectangle<int> toggleModule;
    juce::Rectangle<int> qualityModule;
    juce::Rectangle<int> yinValueWell;
    juce::Rectangle<int> yangValueWell;
    juce::Image staticLayer;
    float staticLayerScale = 0.0f;
    juce::Point<int> staticLayerSize;

    // Display-only easing of each rotary's drawn position.
    struct KnobMotion {
        juce::Slider* slider = nullptr;
        float shown = 0.0f;
    };
    std::array<KnobMotion, 5> knobMotion {};
    std::unique_ptr<juce::VBlankAttachment> vblank;
    double lastVBlankTime = 0.0;
    juce::StringArray userPresetNames;
    int presetItemCount = 0;
    // Program the browser is showing, or userPresetSentinel while a user
    // preset is the selected entry. The refresh timer only syncs the browser
    // when this no longer matches the processor's factory index.
    int lastProgram = -1;
    static constexpr int userPresetSentinel = -2;
    static constexpr int userPresetIdBase = 1000;
    // -1 forces the first refreshQualityTierLabels() call to do the work.
    double lastQualityRate = -1.0;
    bool lastHighDistinct = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessorEditor)
};
