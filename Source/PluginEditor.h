#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/LookAndFeel.h"
#include "UI/Meter.h"

#include <array>
#include <memory>
#include <vector>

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
        enum class Role { plain, yin, yinHarmonics, yang, yangHarmonics };

        juce::String text;
        juce::Rectangle<int> area;
        float size = 11.0f;
        bool centred = true;
        Role role = Role::plain;
    };

    struct MacroInputWatcher final : juce::KeyListener {
        YinYengAudioProcessorEditor& owner;
        int macroIndex;
        MacroInputWatcher(YinYengAudioProcessorEditor& editor, int index)
            : owner(editor), macroIndex(index) {}
        bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    };

    void configureControls();
    void configureReadouts();
    void configureFocusOrder();
    void bindParameters();
    void configureValueFormatting();
    void connectCallbacks();
    void timerCallback() override;
    void layoutHeader(int toggleWidth);
    void layoutStage(int toggleWidth);
    void layoutStrip(int toggleWidth);
    void paintBackdrop(juce::Graphics&);
    void paintHeader(juce::Graphics&);
    void paintStrip(juce::Graphics&);
    void paintStageFrame(juce::Graphics&);
    void paintEmblem(juce::Graphics&);
    void paintMeterScale(juce::Graphics&);
    void paintCaptions(juce::Graphics&);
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
    std::array<juce::Rectangle<int>, 2> stripModules;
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
    // Factory recall generation captured when a user preset took over the browser.
    std::uint32_t sentinelFactoryGeneration = 0;
    std::array<int, 2> macroReadoutFrames { 0, 0 };
    static constexpr int readoutHoldFrames = 18;
    static constexpr int readoutFadeFrames = 8;
    static constexpr int userPresetSentinel = -2;
    static constexpr int userPresetIdBase = 1000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessorEditor)
};
