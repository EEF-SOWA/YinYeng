#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

#include <array>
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
    juce::Colour backdropBottom;
};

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
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;

    // House face for every skin: Hiragino Mincho ProN, tracked for captions.
    juce::Font captionFont(float size, bool bold = false) const;
    juce::Font titleFont(float size, bool bold = false) const;

    static constexpr int macroNone = 0;
    static constexpr int macroYin = 1;
    static constexpr int macroYang = 2;

private:
    void applyPalette();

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

// Slim vertical level meter with a slow-falling peak marker.
class YinYengMeter final : public juce::Component {
public:
    explicit YinYengMeter(bool isOutput);
    void setLevel(float linearPeak) noexcept;
    float yForDb(float db) const noexcept;
    bool isClipping() const noexcept { return clipFrames > 0; }
    void paint(juce::Graphics&) override;

private:
    bool output = false;
    float level = 0.0f;
    float hold = 0.0f;
    // About one second at the editor's 30 Hz refresh.
    static constexpr int clipHoldFrames = 30;
    int clipFrames = 0;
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

    struct MacroInputWatcher final : juce::KeyListener {
        YinYengAudioProcessorEditor& owner;
        int macroIndex;
        MacroInputWatcher(YinYengAudioProcessorEditor& editor, int index)
            : owner(editor), macroIndex(index) {}
        bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    };

    void timerCallback() override;
    void configureRotary(juce::Slider&, const juce::String& componentId, const juce::String& title,
                         const juce::String& tooltip, int macroRole);
    void bindMacroTextBoxes();
    void showMacroReadout(int macroIndex);
    void updateMacroReadouts(bool advanceFade);
    void buildPresetBrowser();
    void buildSkinSelector();
    void refreshPresetSelection();
    void syncUserPresetList();
    void promptSaveUserPreset();
    void saveUserPresetAs(const juce::String& name);
    void applySkinFromSelector();
    float gwaeHalf() const;
    std::array<juce::Point<float>, 4> gwaeCorners() const;
    juce::Font captionFontFor(const Caption&) const;
    juce::String balanceText() const;
    juce::Rectangle<int> emblemRepaintArea() const;
    void repaintEmblem();
    void syncLinkedYang();
    double audibleYang() const;

    YinYengAudioProcessor& processor;
    YinYengLookAndFeel lookAndFeel;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;
    MacroInputWatcher yinWatcher { *this, 0 };
    MacroInputWatcher yangWatcher { *this, 1 };

    juce::Slider yinMacro;
    juce::Slider yangMacro;
    juce::Slider inputTrim;
    juce::Slider mix;
    juce::Slider outputTrim;
    juce::ComboBox quality;
    juce::ToggleButton analogFinish;
    juce::ComboBox presetBrowser;
    juce::TextButton savePreset { "SAVE" };
    juce::ComboBox skinSelector;
    juce::ToggleButton autoGain { "AUTO GAIN" };
    juce::ToggleButton bypass { "BYPASS" };
    juce::ToggleButton linkKnob { "LINK" };
    juce::ToggleButton punish;
    juce::Label compensationReadout;
    YinYengMeter inputMeter { false };
    YinYengMeter outputMeter { true };
    juce::Label inputReadout;
    juce::Label outputReadout;
    juce::Label deltaReadout;
    int levelReadoutTicks = 0;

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
    std::unique_ptr<ButtonAttachment> punishAttachment;

    std::vector<Caption> captions;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<int> stageArea;
    juce::Rectangle<int> centreColumn;
    juce::Rectangle<int> stripArea;
    std::array<juce::Rectangle<int>, 3> stripModules;
    juce::Rectangle<float> emblemArea;
    juce::Rectangle<int> balanceArea;
    juce::Rectangle<int> balanceValueArea;
    juce::StringArray userPresetNames;
    int presetItemCount = 0;
    // Program the browser is showing, or userPresetSentinel while a user
    // preset is the selected entry. The refresh timer only syncs the browser
    // when this no longer matches the processor's factory index.
    int lastProgram = -1;
    // Lets the timer notice a state restore or save that changed the user list.
    std::uint32_t seenUserPresetGeneration = 0;
    // Factory index captured when a user preset took over the browser. If the
    // host changes program afterwards, the sentinel must be released so the
    // browser follows the new selection instead of staying on the user entry.
    int sentinelFactoryProgram = -1;
    std::array<int, 2> macroReadoutFrames { 0, 0 };
    static constexpr int readoutHoldFrames = 18;
    static constexpr int readoutFadeFrames = 8;
    static constexpr int userPresetSentinel = -2;
    static constexpr int userPresetIdBase = 1000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessorEditor)
};
