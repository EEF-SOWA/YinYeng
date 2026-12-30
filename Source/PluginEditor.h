#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/EditorLayout.h"
#include "UI/HarmonicPreview.h"
#include "UI/LookAndFeel.h"
#include "UI/Meter.h"
#include "UI/PresetBrowser.h"

#include <functional>
#include <memory>

struct EditorTestAccess;

class YinYengAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                          private juce::Timer {
public:
    explicit YinYengAudioProcessorEditor(YinYengAudioProcessor&);
    ~YinYengAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    class PopupComboBox final : public juce::ComboBox {
    public:
        void showPopup() override {
            if (onPopupOpening != nullptr)
                onPopupOpening();
            beginChange();
            juce::ComboBox::showPopup();
        }
        bool keyPressed(const juce::KeyPress& key) override {
            if (key == juce::KeyPress::upKey || key == juce::KeyPress::leftKey
                || key == juce::KeyPress::downKey || key == juce::KeyPress::rightKey)
                beginChange();
            return juce::ComboBox::keyPressed(key);
        }
        void beginChange() {
            if (isEnabled() && onBeforeChange != nullptr)
                onBeforeChange();
        }
        std::function<void()> onPopupOpening;
        std::function<void()> onBeforeChange;
    };

    class UndoableToggleButton final : public juce::ToggleButton {
    public:
        explicit UndoableToggleButton(const juce::String& text = {}) : juce::ToggleButton(text) {}

    protected:
        friend struct EditorTestAccess;
        void internalClickCallback(const juce::ModifierKeys& modifiers) override {
            if (isEnabled() && onGestureBegin != nullptr)
                onGestureBegin();
            juce::ToggleButton::internalClickCallback(modifiers);
            if (onGestureEnd != nullptr)
                onGestureEnd();
        }

    public:
        std::function<void()> onGestureBegin;
        std::function<void()> onGestureEnd;
    };

    class RotarySlider final : public juce::Slider {
    public:
        void mouseDown(const juce::MouseEvent&) override;
        juce::String clipboardText() const {
            return juce::String(getValue() * clipboardScale, 8) + (clipboardScale > 1.0 ? " %" : " dB");
        }
        double clipboardScale = 1.0;
    };

    friend struct EditorTestAccess;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void configureControls();
    void configureReadouts();
    void configureFocusOrder();
    void bindParameters();
    void configureValueFormatting();
    void connectCallbacks();
    void timerCallback() override;
    void configureRotary(juce::Slider&, const juce::String& componentId, const juce::String& title,
                         const juce::String& tooltip, int macroRole);
    HarmonicPreview::Params harmonicParams() const;
    void refreshPreview();
    void refreshMacroState();
    void refreshMatchReadout();
    void syncHeaderActionStates();
    juce::String balanceText() const;
    void repaintBalance();
    void refreshOutputTapeCaption();
    void syncLinkedYang();
    double audibleYang() const;

    YinYengAudioProcessor& processor;
    YinYengLookAndFeel lookAndFeel;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    RotarySlider yinMacro;
    RotarySlider yangMacro;
    RotarySlider inputTrim;
    RotarySlider mix;
    RotarySlider outputTrim;
    PopupComboBox quality;
    UndoableToggleButton analogFinish;
    juce::TextButton presetPrev;
    PopupComboBox presetBrowser;
    juce::TextButton presetNext;
    juce::TextButton savePreset { "SAVE" };
    juce::TextButton undoButton;
    juce::TextButton redoButton;
    juce::TextButton abToggle;
    juce::TextButton abCopy;
    yinyeng::ui::PresetBrowser presetBrowserController;
    UndoableToggleButton autoGain { "AUTO GAIN" };
    UndoableToggleButton bypass { "BYPASS" };
    UndoableToggleButton linkKnob { "LINK" };
    UndoableToggleButton punish;
    juce::Label compensationReadout;
    YinYengMeter inputMeter { false };
    YinYengMeter outputMeter { true };
    juce::Label inputReadout;
    juce::Label outputReadout;
    juce::Label deltaReadout;
    int levelReadoutTicks = 0;
    bool tapeCaptionShown = false;
    // Quantized UI readout caches skip redundant String allocs and Label/alpha updates on steady ticks.
    static constexpr int kReadoutSilent = -10000;
    int lastInTenths = kReadoutSilent;
    int lastOutTenths = kReadoutSilent;
    int lastDeltaTenths = kReadoutSilent;
    bool lastDeltaNeg = false;
    int lastCompTenths = 0;
    bool lastCompNeg = false;
    int lastMatchAutoGain = -1;
    int lastMacroLinked = -1;
    int lastMacroDimmed = -1;
    int lastCanUndo = -1;
    int lastCanRedo = -1;
    int lastSlotB = -1;
    double lastLinkedYinValue = -1.0;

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

    yinyeng::ui::EditorLayout layout;
    HarmonicPreview::Snapshot previewSnapshot;
    HarmonicPreview::Params previewParams;
    bool previewValid = false;
    bool persistEditorSize = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessorEditor)
};
