#include "PluginEditor.h"
#include "UI/EditorDrawing.h"
#include "UI/Tokens.h"

#include <cmath>

using namespace yinyeng::ui;
using namespace yinyeng::ui::tokens;

namespace {
constexpr float rotaryStart = juce::MathConstants<float>::pi * 1.25f;
constexpr float rotaryEnd   = juce::MathConstants<float>::pi * 2.75f;

juce::Label* sliderTextBox(juce::Slider& slider) noexcept {
    for (auto* child : slider.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            return label;
    return nullptr;
}

bool sameParams(const HarmonicPreview::Params& a, const HarmonicPreview::Params& b) noexcept {
    return juce::approximatelyEqual(a.yin, b.yin) && juce::approximatelyEqual(a.yang, b.yang)
        && juce::approximatelyEqual(a.inputDb, b.inputDb) && juce::approximatelyEqual(a.mix, b.mix)
        && juce::approximatelyEqual(a.outputDb, b.outputDb) && a.punish == b.punish
        && a.analogFinish == b.analogFinish && a.bypassed == b.bypassed;
}
} // namespace

void YinYengAudioProcessorEditor::RotarySlider::mouseDown(const juce::MouseEvent& event) {
    const auto applyWithGesture = [](RotarySlider& slider, double newValue) {
        const juce::Slider::ScopedDragNotification drag(slider);
        slider.setValue(newValue, juce::sendNotificationSync);
    };
    if (isEnabled()) {
        if (event.mods.isAltDown() && !event.mods.isPopupMenu() && isDoubleClickReturnEnabled()) {
            applyWithGesture(*this, getDoubleClickReturnValue());
            return;
        }
        if (event.mods.isPopupMenu()) {
            const auto clipboard = juce::SystemClipboard::getTextFromClipboard();
            const auto hasDigit = clipboard.containsAnyOf("0123456789");
            juce::PopupMenu menu;
            menu.addItem(1, "Reset to Default", isDoubleClickReturnEnabled());
            menu.addItem(2, "Enter Value...");
            menu.addSeparator();
            menu.addItem(3, "Copy Value");
            menu.addItem(4, "Paste Value", hasDigit);
            const auto safeSelf = juce::Component::SafePointer<RotarySlider>(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                               [safeSelf, clipboard, applyWithGesture](int result) {
                                   if (safeSelf == nullptr)
                                       return;
                                   if (result == 1)
                                       applyWithGesture(*safeSelf, safeSelf->getDoubleClickReturnValue());
                                   else if (result == 2) {
                                       if (auto* box = sliderTextBox(*safeSelf))
                                           box->showEditor();
                                   } else if (result == 3) {
                                       juce::SystemClipboard::copyTextToClipboard(
                                           safeSelf->clipboardText());
                                   } else if (result == 4) {
                                       applyWithGesture(*safeSelf, safeSelf->getValueFromText(clipboard));
                                   }
                               });
            return;
        }
    }
    juce::Slider::mouseDown(event);
}

bool YinYengAudioProcessorEditor::RotarySlider::keyPressed(const juce::KeyPress& key) {
    if (isEnabled() && !isMouseButtonDown() && !key.getModifiers().isAnyModifierKeyDown()
        && (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey
            || key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)) {
        const juce::Slider::ScopedDragNotification drag(*this);
        return juce::Slider::keyPressed(key);
    }
    return juce::Slider::keyPressed(key);
}

//==============================================================================
YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p),
      presetBrowserController(p, *this, presetBrowser, savePreset, presetPrev, presetNext) {
    setOpaque(true);
    setWantsKeyboardFocus(true);
    setLookAndFeel(&lookAndFeel);
    tooltipWindow = std::make_unique<juce::TooltipWindow>(this, 520);

    configureControls();
    configureReadouts();
    configureFocusOrder();
    bindParameters();
    configureValueFormatting();
    // Formatting refreshes the stored YANG text even when LINK is already active.
    lastLinkedYinValue = -1.0;
    syncLinkedYang();
    refreshMatchReadout();
    syncHeaderActionStates();
    connectCallbacks();
    presetBrowserController.refreshSelection();

    const auto savedSize = processor.getSavedEditorSize();
    setResizable(true, true);
    setResizeLimits(YinYengAudioProcessor::kMinEditorWidth, YinYengAudioProcessor::kMinEditorHeight,
                    YinYengAudioProcessor::kMaxEditorWidth, YinYengAudioProcessor::kMaxEditorHeight);
    getConstrainer()->setFixedAspectRatio(0.0);
    setSize(savedSize.x, savedSize.y);
    persistEditorSize = true;
    startTimerHz(30);
}

YinYengAudioProcessorEditor::~YinYengAudioProcessorEditor() {
    stopTimer();
    tooltipWindow.reset();
    setLookAndFeel(nullptr);
}

void YinYengAudioProcessorEditor::configureControls() {
    configureRotary(yinMacro, "yinMacro", "Yin macro, odd harmonic drive",
                    "YIN - odd harmonic series (3rd, 5th, 7th...). Adds hollow, woody weight and "
                    "presence that keeps a vocal or snare forward without extra level.",
                    YinYengLookAndFeel::macroYin);
    configureRotary(yangMacro, "yangMacro", "Yang macro, even harmonic drive",
                    "YANG - even harmonic series (2nd, 4th, 6th...). Adds warm, round body and "
                    "sheen that thickens kicks, bass and toms.",
                    YinYengLookAndFeel::macroYang);
    configureRotary(inputTrim, yinyeng::params::kInput, "Input trim in decibels",
                    "Drive into the harmonic stage. Higher input means more saturation.",
                    YinYengLookAndFeel::macroNone);
    configureRotary(mix, yinyeng::params::kMix, "Dry wet mix",
                    "Parallel blend between the dry signal and the harmonically enhanced signal.",
                    YinYengLookAndFeel::macroNone);
    mix.setDoubleClickReturnValue(true, 1.0);
    configureRotary(outputTrim, yinyeng::params::kOutput, "Output trim in decibels",
                    "Final output trim applied after auto gain compensation. Above 0 dB it drives a tape stage: "
                    "loud material rounds off and compresses, quiet material passes at full gain.",
                    YinYengLookAndFeel::macroNone);

    // Suffixes are supplied by the custom text formatters below.
    for (auto* anySlider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim })
        anySlider->setTextValueSuffix("");

    quality.setComponentID(yinyeng::params::kQuality);
    quality.setTitle("Processing quality");
    quality.setTooltip("Eco, Normal and High trade CPU for oversampling headroom and alias rejection.");
    quality.addItemList({ "ECO", "NORMAL", "HIGH" }, 1);
    quality.setWantsKeyboardFocus(true);
    addAndMakeVisible(quality);

    presetPrev.setComponentID("presetPrev");
    presetPrev.setTitle("Previous preset");
    presetPrev.setTooltip("Step to the previous factory or user preset.");
    presetPrev.getProperties().set("capsuleEdge", 1);
    presetPrev.getProperties().set("iconRole", "prev");
    presetPrev.setWantsKeyboardFocus(true);
    addAndMakeVisible(presetPrev);

    presetBrowser.setComponentID("presetBrowser");
    presetBrowser.setTitle("Preset browser");
    presetBrowser.setTooltip("Factory presets grouped by source, plus your saved user presets under USER.");
    presetBrowser.getProperties().set("capsuleEdge", 2);
    presetBrowser.setWantsKeyboardFocus(true);
    presetBrowser.setTextWhenNothingSelected("SELECT PRESET");
    addAndMakeVisible(presetBrowser);
    presetBrowserController.initialise();

    presetNext.setComponentID("presetNext");
    presetNext.setTitle("Next preset");
    presetNext.setTooltip("Step to the next factory or user preset.");
    presetNext.getProperties().set("capsuleEdge", 3);
    presetNext.getProperties().set("iconRole", "next");
    presetNext.setWantsKeyboardFocus(true);
    addAndMakeVisible(presetNext);

    savePreset.setComponentID("savePreset");
    savePreset.setTitle("Save user preset");
    savePreset.setTooltip("Store the current settings as a user preset. Saved presets are stored on disk and travel with the session.");
    savePreset.setWantsKeyboardFocus(true);
    addAndMakeVisible(savePreset);

    undoButton.setComponentID("undoButton");
    undoButton.setTitle("Undo");
    undoButton.setTooltip("Undo the last parameter or preset change (Cmd+Z / Ctrl+Z).");
    undoButton.getProperties().set("capsuleEdge", 1);
    undoButton.getProperties().set("iconRole", "undo");
    undoButton.setWantsKeyboardFocus(true);
    addAndMakeVisible(undoButton);

    redoButton.setComponentID("redoButton");
    redoButton.setTitle("Redo");
    redoButton.setTooltip("Redo the last undone change (Shift+Cmd+Z / Ctrl+Y).");
    redoButton.getProperties().set("capsuleEdge", 3);
    redoButton.getProperties().set("iconRole", "redo");
    redoButton.setWantsKeyboardFocus(true);
    addAndMakeVisible(redoButton);

    abToggle.setComponentID("abToggle");
    abToggle.setTitle("A/B compare");
    abToggle.setTooltip("Switch between comparison slots A and B (host bypass is unaffected).");
    abToggle.getProperties().set("capsuleEdge", 1);
    abToggle.getProperties().set("iconRole", "ab");
    abToggle.setClickingTogglesState(false);
    abToggle.setWantsKeyboardFocus(true);
    addAndMakeVisible(abToggle);

    abCopy.setComponentID("abCopy");
    abCopy.setTitle("Copy A/B slot");
    abCopy.setTooltip("Copy slot A settings to slot B.");
    abCopy.getProperties().set("capsuleEdge", 3);
    abCopy.getProperties().set("iconRole", "abCopy");
    abCopy.setWantsKeyboardFocus(true);
    addAndMakeVisible(abCopy);

    autoGain.setComponentID(yinyeng::params::kAutoGain);
    autoGain.setTitle("Auto gain compensation");
    autoGain.setTooltip("Level-matches the processed signal to the input so louder never sounds better by accident.");
    autoGain.setWantsKeyboardFocus(true);
    addAndMakeVisible(autoGain);

    analogFinish.setComponentID(yinyeng::params::kAnalogFinish);
    analogFinish.setButtonText("ANALOG");
    analogFinish.setTitle("Analog finish");
    analogFinish.setTooltip("Adds a level-tracked high-frequency softening and a quiet analog-style noise floor. Digital silence stays exactly silent.");
    analogFinish.setWantsKeyboardFocus(true);
    addAndMakeVisible(analogFinish);

    bypass.setComponentID(yinyeng::params::kBypass);
    bypass.setTitle("Bypass");
    bypass.setTooltip("Latency-aligned soft bypass for click-free A/B comparison.");
    bypass.setWantsKeyboardFocus(true);
    addAndMakeVisible(bypass);

    punish.setComponentID(yinyeng::params::kPunish);
    punish.setButtonText("PUNISH");
    punish.setTitle(juce::String::fromUTF8("역린 (Punish)"));
    punish.setTooltip(juce::String::fromUTF8("역린 · PUNISH - drives the harmonic stage 12 dB harder and takes it back off the "
                                             "generated colour, so the dry signal and Auto Gain level stay put."));
    punish.setWantsKeyboardFocus(true);
    addAndMakeVisible(punish);

    linkKnob.setComponentID(yinyeng::params::kLink);
    linkKnob.setTitle("Link");
    linkKnob.setTooltip("Yin drives both macros; the stored Yang value returns when unlinked.");
    linkKnob.setWantsKeyboardFocus(true);
    addAndMakeVisible(linkKnob);
}

void YinYengAudioProcessorEditor::configureReadouts() {
    compensationReadout.setComponentID("compensationReadout");
    compensationReadout.setName("Auto gain compensation readout");
    compensationReadout.setTitle("Auto gain compensation readout");
    compensationReadout.setTooltip("Live gain the level matcher is applying to keep loudness constant.");
    compensationReadout.setJustificationType(juce::Justification::centred);
    compensationReadout.setText("+0.0 dB", juce::dontSendNotification);
    addAndMakeVisible(compensationReadout);

    inputMeter.setComponentID("inputMeter");
    inputMeter.setTitle("Input level meter");
    inputMeter.setName("Input level meter");
    inputMeter.setTooltip("Input peak level meter (-60 to +12 dBFS). Click to clear peak hold and clip indicator.");
    addAndMakeVisible(inputMeter);

    outputMeter.setComponentID("outputMeter");
    outputMeter.setTitle("Output level meter");
    outputMeter.setName("Output level meter");
    outputMeter.setTooltip("Output peak level meter (-60 to +12 dBFS). Click to clear peak hold and clip indicator.");
    addAndMakeVisible(outputMeter);

    const std::pair<juce::Label*, const char*> levelReadouts[] = { { &inputReadout, "inputReadout" },
                                                                   { &outputReadout, "outputReadout" },
                                                                   { &deltaReadout, "deltaReadout" } };
    for (const auto& [label, id] : levelReadouts) {
        label->setComponentID(id);
        label->setTitle(id);
        label->setJustificationType(juce::Justification::centred);
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*label);
    }
    const auto& palette = lookAndFeel.getPalette();
    compensationReadout.setColour(juce::Label::textColourId, palette.text);
    inputReadout.setColour(juce::Label::textColourId, palette.meterFill);
    outputReadout.setColour(juce::Label::textColourId, palette.meterFill);
    deltaReadout.setColour(juce::Label::textColourId, palette.textMuted);
    inputReadout.setText("IN -- dB", juce::dontSendNotification);
    outputReadout.setText("OUT -- dB", juce::dontSendNotification);
    deltaReadout.setText(juce::String::fromUTF8("\xce\x94 -- dB"), juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::configureFocusOrder() {
    // Tab follows the signal path, then the header.
    juce::Component* const focusOrder[] = { &yinMacro, &yangMacro, &linkKnob, &inputTrim, &mix, &outputTrim, &punish,
                                            &analogFinish, &autoGain, &quality, &presetPrev, &presetBrowser,
                                            &presetNext, &savePreset, &undoButton, &redoButton, &abToggle, &abCopy,
                                            &bypass };
    int focusIndex = 0;
    for (auto* control : focusOrder)
        control->setExplicitFocusOrder(++focusIndex);
}

void YinYengAudioProcessorEditor::bindParameters() {
    auto& state = processor.parameters;
    yinAttachment    = std::make_unique<SliderAttachment>(state, yinyeng::params::kYin, yinMacro);
    yangAttachment   = std::make_unique<SliderAttachment>(state, yinyeng::params::kYang, yangMacro);
    inputAttachment  = std::make_unique<SliderAttachment>(state, yinyeng::params::kInput, inputTrim);
    mixAttachment    = std::make_unique<SliderAttachment>(state, yinyeng::params::kMix, mix);
    outputAttachment = std::make_unique<SliderAttachment>(state, yinyeng::params::kOutput, outputTrim);
    const std::pair<RotarySlider*, const char*> rotaryParams[] = {
        { &yinMacro, yinyeng::params::kYin }, { &yangMacro, yinyeng::params::kYang },
        { &inputTrim, yinyeng::params::kInput }, { &mix, yinyeng::params::kMix },
        { &outputTrim, yinyeng::params::kOutput }
    };
    for (const auto& [slider, id] : rotaryParams) {
        slider->onDragStart = [this, id] { processor.beginUndoGesture(id); };
        slider->onDragEnd = [this] {
            processor.endUndoGesture();
            syncHeaderActionStates();
            presetBrowserController.refreshSelection();
        };
    }
    // Seed from the restored value so opening above 0 dB and lowering it still repaints the caption.
    tapeCaptionShown = outputTrim.getValue() > 0.05;
    qualityAttachment = std::make_unique<juce::ParameterAttachment>(
        *state.getParameter(yinyeng::params::kQuality), [this](float value) {
            quality.setSelectedItemIndex(juce::jlimit(0, 2, juce::roundToInt(value)),
                                         juce::dontSendNotification);
        });
    qualityAttachment->sendInitialUpdate();
    autoGainAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kAutoGain, autoGain);
    analogFinishAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kAnalogFinish, analogFinish);
    bypassAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kBypass, bypass);
    punishAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kPunish, punish);
    linkAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kLink, linkKnob);

    // The waveform, balance emblem and MATCH well live in the editor's own paint(),
    // so every attached parameter invalidates them when drag, automation or recall moves it.
    yinMacro.onValueChange = [this] { syncLinkedYang(); refreshPreview(); };
    yangMacro.onValueChange = [this] {
        // Host automation or recall on YANG calls updateText(); restore YIN's text while linked.
        lastLinkedYinValue = -1.0;
        syncLinkedYang();
        refreshPreview();
    };
    for (auto* slider : { &inputTrim, &mix })
        slider->onValueChange = [this] { refreshPreview(); };
    outputTrim.onValueChange = [this] {
        refreshOutputTapeCaption();
        refreshPreview();
    };
    const auto refreshAll = [this] { syncLinkedYang(); refreshPreview(); };
    for (auto* button : { &punish, &analogFinish, &bypass, &linkKnob })
        button->onClick = refreshAll;
    autoGain.onClick = [this] { syncLinkedYang(); refreshPreview(); refreshMatchReadout(); };
    const std::pair<UndoableToggleButton*, const char*> undoButtons[] = {
        { &punish, yinyeng::params::kPunish }, { &analogFinish, yinyeng::params::kAnalogFinish },
        { &linkKnob, yinyeng::params::kLink }, { &autoGain, yinyeng::params::kAutoGain }
    };
    for (const auto& [button, id] : undoButtons) {
        button->onGestureBegin = [this, id] { processor.beginUndoGesture(id); };
        button->onGestureEnd = [this] { processor.endUndoGesture(); };
    }
    syncLinkedYang();
    refreshMatchReadout();
    refreshPreview();
}

void YinYengAudioProcessorEditor::configureValueFormatting() {
    // Commercial-grade readouts: normalised controls read as percentages, trims as
    // signed decibels. Attachments install their own formatters, so override after.
    for (auto* percentSlider : { &yinMacro, &yangMacro, &mix }) {
        percentSlider->textFromValueFunction = [](double value) {
            return juce::String(juce::roundToInt(value * 100.0)) + " %";
        };
        percentSlider->valueFromTextFunction = [](const juce::String& text) {
            return juce::jlimit(0.0, 1.0, text.retainCharacters("0123456789.-").getDoubleValue() / 100.0);
        };
        percentSlider->clipboardScale = 100.0;
    }
    for (auto* trimSlider : { &inputTrim, &outputTrim }) {
        trimSlider->textFromValueFunction = [](double value) {
            const auto rounded = std::abs(value) < 0.05 ? 0.0 : value;
            return (rounded > 0.0 ? "+" : "") + juce::String(rounded, 1) + " dB";
        };
        trimSlider->valueFromTextFunction = [](const juce::String& text) {
            return juce::jlimit(-24.0, 24.0, text.retainCharacters("0123456789.-+").getDoubleValue());
        };
    }
    for (auto* anySlider : { &yinMacro, &yangMacro, &mix, &inputTrim, &outputTrim })
        anySlider->updateText();
}

void YinYengAudioProcessorEditor::connectCallbacks() {
    presetBrowser.onPopupOpening = [this] { presetBrowserController.refreshUserPresetList(); };
    presetBrowserController.connect();
    quality.onChange = [this] {
        const auto index = quality.getSelectedItemIndex();
        if (index < 0 || qualityAttachment == nullptr)
            return;
        processor.beginUndoGesture(yinyeng::params::kQuality);
        qualityAttachment->setValueAsCompleteGesture(static_cast<float>(index));
        processor.endUndoGesture();
        syncHeaderActionStates();
    };
    abToggle.onClick = [this] {
        processor.toggleABSlot();
        syncHeaderActionStates();
        presetBrowserController.refreshSelection();
    };
    abCopy.onClick = [this] {
        processor.copyActiveSlotToOther();
        syncHeaderActionStates();
    };
    undoButton.onClick = [this] {
        processor.performUndo();
        syncHeaderActionStates();
        presetBrowserController.refreshSelection();
    };
    redoButton.onClick = [this] {
        processor.performRedo();
        syncHeaderActionStates();
        presetBrowserController.refreshSelection();
    };
}

bool YinYengAudioProcessorEditor::keyPressed(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    const auto cmd = mods.isCommandDown() || mods.isCtrlDown();
    if (cmd && (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z')) {
        if (mods.isShiftDown())
            processor.performRedo();
        else
            processor.performUndo();
        syncHeaderActionStates();
        presetBrowserController.refreshSelection();
        return true;
    }
    if (cmd && !mods.isShiftDown() && (key.getKeyCode() == 'y' || key.getKeyCode() == 'Y')) {
        processor.performRedo();
        syncHeaderActionStates();
        presetBrowserController.refreshSelection();
        return true;
    }
    return false;
}

void YinYengAudioProcessorEditor::syncHeaderActionStates() {
    const auto undoInt = processor.canUndo() ? 1 : 0;
    if (undoInt != lastCanUndo) {
        lastCanUndo = undoInt;
        undoButton.setEnabled(undoInt == 1);
    }
    const auto redoInt = processor.canRedo() ? 1 : 0;
    if (redoInt != lastCanRedo) {
        lastCanRedo = redoInt;
        redoButton.setEnabled(redoInt == 1);
    }
    const auto slotBInt = processor.isSlotBActive() ? 1 : 0;
    if (slotBInt != lastSlotB) {
        lastSlotB = slotBInt;
        abToggle.setToggleState(slotBInt == 1, juce::dontSendNotification);
        abToggle.repaint();
        abCopy.setTooltip(slotBInt == 1 ? "Copy slot B settings to slot A."
                                        : "Copy slot A settings to slot B.");
    }
}

void YinYengAudioProcessorEditor::configureRotary(juce::Slider& slider, const juce::String& componentId,
                                                  const juce::String& title, const juce::String& tooltip,
                                                  int macroRole) {
    slider.setComponentID(componentId);
    slider.setName(title);
    slider.setTitle(title);
    slider.setTooltip(tooltip);
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setRotaryParameters(rotaryStart, rotaryEnd, true);
    slider.setWantsKeyboardFocus(true);
    slider.setRepaintsOnMouseActivity(true);
    slider.setMouseDragSensitivity(220);
    slider.setVelocityBasedMode(false);
    slider.setDoubleClickReturnValue(true, 0.0);
    slider.getProperties().set("macroRole", macroRole);
    addAndMakeVisible(slider);
    // Create the editable label after the slider inherits the editor look and feel.
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, small.trimReadoutHeight);
}

HarmonicPreview::Params YinYengAudioProcessorEditor::harmonicParams() const {
    HarmonicPreview::Params p;
    p.yin = yinMacro.getValue();
    p.yang = audibleYang();
    p.inputDb = inputTrim.getValue();
    p.mix = mix.getValue();
    p.outputDb = outputTrim.getValue();
    p.punish = punish.getToggleState();
    p.analogFinish = analogFinish.getToggleState();
    p.bypassed = bypass.getToggleState();
    return p;
}

void YinYengAudioProcessorEditor::refreshPreview() {
    const auto params = harmonicParams();
    if (previewValid && sameParams(params, previewParams))
        return;
    previewParams = params;
    previewSnapshot = HarmonicPreview::compute(params);
    previewValid = true;
    repaintBalance();
}

void YinYengAudioProcessorEditor::refreshMacroState() {
    // Value boxes stay visible and clickable at rest; linked YANG and BYPASSED dim them like their dials.
    const auto linked = linkKnob.getToggleState();
    const auto dimmed = bypass.getToggleState();
    const auto linkedInt = linked ? 1 : 0;
    const auto dimmedInt = dimmed ? 1 : 0;
    if (linkedInt == lastMacroLinked && dimmedInt == lastMacroDimmed)
        return;
    lastMacroLinked = linkedInt;
    lastMacroDimmed = dimmedInt;
    for (auto* macro : { &yinMacro, &yangMacro }) {
        if (auto* label = sliderTextBox(*macro)) {
            const auto dim = dimmed || (macro == &yangMacro && linked);
            label->setAlpha(dim ? 0.55f : 1.0f);
        }
    }
    if (lookAndFeel.isBypassed() != dimmed) {
        lookAndFeel.setBypassed(dimmed);
        yinMacro.repaint();
        yangMacro.repaint();
        if (!layout.yinTitleArea.isEmpty())
            repaint(layout.yinTitleArea);
        if (!layout.yangTitleArea.isEmpty())
            repaint(layout.yangTitleArea);
        if (!layout.yinFootArea.isEmpty())
            repaint(layout.yinFootArea);
        if (!layout.yangFootArea.isEmpty())
            repaint(layout.yangFootArea);
    }
}

void YinYengAudioProcessorEditor::refreshOutputTapeCaption() {
    const auto tapeNow = outputTrim.getValue() > 0.05;
    if (tapeNow == tapeCaptionShown)
        return;
    tapeCaptionShown = tapeNow;
    if (!layout.outputCaptionArea.isEmpty())
        repaint(layout.outputCaptionArea);
}

void YinYengAudioProcessorEditor::refreshMatchReadout() {
    const auto on = autoGain.getToggleState();
    const auto onInt = on ? 1 : 0;
    if (onInt == lastMatchAutoGain)
        return;
    lastMatchAutoGain = onInt;
    const auto colour = on ? lookAndFeel.getPalette().text
                           : lookAndFeel.getPalette().textMuted.withAlpha(0.72f);
    compensationReadout.setColour(juce::Label::textColourId, colour);
}

// Timer-driven because presets and automation change the toggle without a click.
void YinYengAudioProcessorEditor::syncLinkedYang() {
    const auto linked = linkKnob.getToggleState();
    const auto wasLinked = !yangMacro.isEnabled();
    const auto yinValue = yinMacro.getValue();
    if (linked != wasLinked) {
        yangMacro.setEnabled(!linked);
        // The visible box follows YIN while linked; the stored parameter is untouched.
        if (linked) {
            if (auto* label = sliderTextBox(yangMacro))
                label->setText(yinMacro.getTextFromValue(yinValue), juce::dontSendNotification);
            lastLinkedYinValue = yinValue;
        } else {
            yangMacro.updateText();
            lastLinkedYinValue = -1.0;
        }
    } else if (linked && (lastLinkedYinValue < 0.0 || !juce::approximatelyEqual(yinValue, lastLinkedYinValue))) {
        lastLinkedYinValue = yinValue;
        if (auto* label = sliderTextBox(yangMacro)) {
            const auto text = yinMacro.getTextFromValue(yinValue);
            if (label->getText() != text)
                label->setText(text, juce::dontSendNotification);
        }
    }
    // The stored YANG value stays put for unlinking; only the drawn knob follows YIN.
    const auto position = linked ? static_cast<float>(yinMacro.valueToProportionOfLength(yinValue)) : -1.0f;
    if (!juce::approximatelyEqual(position, lookAndFeel.getLinkedYangPosition())) {
        lookAndFeel.setLinkedYangPosition(position);
        yangMacro.repaint();
        repaintBalance();
    }
    refreshMacroState();
}

double YinYengAudioProcessorEditor::audibleYang() const {
    return linkKnob.getToggleState() ? yinMacro.getValue() : yangMacro.getValue();
}

juce::String YinYengAudioProcessorEditor::balanceText() const {
    if (bypass.getToggleState())
        return "BYPASSED";
    const auto percent = juce::roundToInt((audibleYang() - yinMacro.getValue()) * 100.0);
    return percent == 0 ? juce::String("CENTER")
                        : (percent < 0 ? "YIN +" : "YANG +") + juce::String(std::abs(percent)) + " %";
}

void YinYengAudioProcessorEditor::repaintBalance() {
    const auto area = layout.balanceRepaintArea();
    if (!area.isEmpty())
        repaint(area);
}

void YinYengAudioProcessorEditor::timerCallback() {
    presetBrowserController.syncUserPresetListIfNeeded();
    const auto inPeak = processor.getInputPeak();
    const auto outPeak = processor.getOutputPeak();
    inputMeter.setLevel(inPeak);
    outputMeter.setLevel(outPeak);

    // About 6 Hz: numbers changing at the 30 Hz meter rate cannot be read.
    if (--levelReadoutTicks <= 0) {
        levelReadoutTicks = 5;
        const auto inDb = juce::Decibels::gainToDecibels(inPeak, -100.0f);
        const auto outDb = juce::Decibels::gainToDecibels(outPeak, -100.0f);
        const auto inTenths = inDb <= -60.0f ? kReadoutSilent : juce::roundToInt(inDb * 10.0f);
        const auto outTenths = outDb <= -60.0f ? kReadoutSilent : juce::roundToInt(outDb * 10.0f);
        const auto delta = outDb - inDb;
        const auto deltaTenths = (inDb <= -60.0f || outDb <= -60.0f)
            ? kReadoutSilent : juce::roundToInt(delta * 10.0f);

        const auto dbText = [](float value) {
            return value <= -60.0f ? juce::String("-- dB") : juce::String(value, 1) + " dB";
        };
        if (inTenths != lastInTenths) {
            lastInTenths = inTenths;
            inputReadout.setText("IN " + dbText(inDb), juce::dontSendNotification);
        }
        if (outTenths != lastOutTenths) {
            lastOutTenths = outTenths;
            outputReadout.setText("OUT " + dbText(outDb), juce::dontSendNotification);
        }
        const auto deltaNeg = delta < 0.0f;
        if (deltaTenths != lastDeltaTenths || (deltaTenths != kReadoutSilent && deltaNeg != lastDeltaNeg)) {
            lastDeltaTenths = deltaTenths;
            lastDeltaNeg = deltaNeg;
            deltaReadout.setText(juce::String::fromUTF8("\xce\x94 ")
                                     + (deltaTenths == kReadoutSilent
                                            ? juce::String("-- dB")
                                            : (delta >= 0.0f ? "+" : "") + juce::String(delta, 1) + " dB"),
                                 juce::dontSendNotification);
        }
    }

    const auto db = processor.getAutoGainCompensationDb();
    const auto safe = std::isfinite(db) ? juce::jlimit(-24.0f, 24.0f, db) : 0.0f;
    const auto compTenths = juce::roundToInt(safe * 10.0f);
    const auto compNeg = safe < 0.0f;
    if (compTenths != lastCompTenths || compNeg != lastCompNeg) {
        lastCompTenths = compTenths;
        lastCompNeg = compNeg;
        compensationReadout.setText((safe >= 0.0f ? "+" : "") + juce::String(safe, 1) + " dB",
                                    juce::dontSendNotification);
    }
    presetBrowserController.refreshSelection();
    syncHeaderActionStates();
    syncLinkedYang();
    refreshOutputTapeCaption();
    refreshMatchReadout();
    refreshPreview();
}

void YinYengAudioProcessorEditor::resized() {
    const auto* previous = layout.hasContent() ? layout.metrics : nullptr;
    layout = EditorLayout::compute(getLocalBounds());
    if (persistEditorSize)
        processor.setSavedEditorSize(getWidth(), getHeight());
    const auto& m = *layout.metrics;
    if (previous != layout.metrics) {
        lookAndFeel.setMetrics(m);
        for (auto* label : { &inputReadout, &outputReadout, &deltaReadout })
            label->setFont(lookAndFeel.captionFont(m.caption, true));
        compensationReadout.setFont(lookAndFeel.captionFont(m.match, true));
        for (auto* slider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim })
            if (auto* label = sliderTextBox(*slider)) {
                label->setFont(lookAndFeel.captionFont(slider == &yinMacro || slider == &yangMacro ? m.value : m.trim, true));
                if (auto* input = label->getCurrentTextEditor())
                    input->applyFontToAllText(label->getFont());
            }
    }

    yinMacro.setBounds(layout.yinMacro);
    yangMacro.setBounds(layout.yangMacro);
    linkKnob.setBounds(layout.link);
    inputMeter.setBounds(layout.inputMeter);
    outputMeter.setBounds(layout.outputMeter);
    inputReadout.setBounds(layout.inputReadout);
    outputReadout.setBounds(layout.outputReadout);
    deltaReadout.setBounds(layout.deltaReadout);

    quality.setBounds(layout.quality);
    presetPrev.setBounds(layout.presetPrev);
    presetBrowser.setBounds(layout.presetBrowser);
    presetNext.setBounds(layout.presetNext);
    savePreset.setBounds(layout.savePreset);
    undoButton.setBounds(layout.undoButton);
    redoButton.setBounds(layout.redoButton);
    abToggle.setBounds(layout.abToggle);
    abCopy.setBounds(layout.abCopy);
    bypass.setBounds(layout.bypass);

    inputTrim.setBounds(layout.trims[0]);
    mix.setBounds(layout.trims[1]);
    outputTrim.setBounds(layout.trims[2]);
    punish.setBounds(layout.punish);
    analogFinish.setBounds(layout.analogFinish);
    autoGain.setBounds(layout.autoGain);
    compensationReadout.setBounds(layout.compensationReadout);
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    const auto params = previewValid ? previewParams : harmonicParams();
    const EditorDrawing::State state { params, previewSnapshot, balanceText() };
    EditorDrawing(g, lookAndFeel, layout, state).paint();
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
