#include "PluginEditor.h"
#include "UI/Drawing.h"
#include "UI/Tokens.h"

#include <algorithm>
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

} // namespace

//==============================================================================
YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p) {
    setLookAndFeel(&lookAndFeel);
    tooltipWindow = std::make_unique<juce::TooltipWindow>(this, 520);

    configureControls();
    configureReadouts();
    bypass.onClick = [this] { repaintEmblem(); }; // also fires for host and preset changes, but not on hover
    configureFocusOrder();
    bindParameters();
    configureValueFormatting();
    connectCallbacks();
    refreshPresetSelection();

    setResizable(true, true);
    setResizeLimits(820, 560, 1180, 760);
    getConstrainer()->setFixedAspectRatio(0.0);
    setSize(820, 560);
    startTimerHz(30);
}

YinYengAudioProcessorEditor::~YinYengAudioProcessorEditor() {
    stopTimer();
    yinMacro.removeKeyListener(&yinWatcher);
    yangMacro.removeKeyListener(&yangWatcher);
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

    presetBrowser.setComponentID("presetBrowser");
    presetBrowser.setTitle("Preset browser");
    presetBrowser.setTooltip("Factory presets grouped by source, plus your saved user presets under USER.");
    presetBrowser.setWantsKeyboardFocus(true);
    presetBrowser.setTextWhenNothingSelected("SELECT PRESET");
    addAndMakeVisible(presetBrowser);
    buildPresetBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();

    savePreset.setComponentID("savePreset");
    savePreset.setTitle("Save user preset");
    savePreset.setTooltip("Store the current settings as a user preset. Saved presets appear under USER and travel with the session.");
    savePreset.setWantsKeyboardFocus(true);
    addAndMakeVisible(savePreset);

    skinSelector.setComponentID("skinSelector");
    skinSelector.setTitle("UI skin");
    skinSelector.setTooltip("Choose the editor colour treatment. This changes appearance only, not the sound.");
    skinSelector.setWantsKeyboardFocus(true);
    addAndMakeVisible(skinSelector);
    buildSkinSelector();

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
    punish.setButtonText(juce::String::fromUTF8("逆鱗 PUNISH"));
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
    compensationReadout.setFont(lookAndFeel.captionFont(textBody, true));
    compensationReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().porcelain);
    compensationReadout.setText("MATCH 0.0 dB", juce::dontSendNotification);
    addAndMakeVisible(compensationReadout);

    inputMeter.setComponentID("inputMeter");
    inputMeter.setTitle("Input level meter");
    inputMeter.setName("Input level meter");
    addAndMakeVisible(inputMeter);

    outputMeter.setComponentID("outputMeter");
    outputMeter.setTitle("Output level meter");
    outputMeter.setName("Output level meter");
    addAndMakeVisible(outputMeter);

    const std::pair<juce::Label*, const char*> levelReadouts[] = { { &inputReadout, "inputReadout" },
                                                                   { &outputReadout, "outputReadout" },
                                                                   { &deltaReadout, "deltaReadout" } };
    for (const auto& [label, id] : levelReadouts) {
        label->setComponentID(id);
        label->setTitle(id);
        label->setJustificationType(juce::Justification::centred);
        label->setFont(lookAndFeel.captionFont(textCaption, true));
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*label);
    }
    inputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yinTint);
    outputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yangTint);
    deltaReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().muted);
}

void YinYengAudioProcessorEditor::configureFocusOrder() {
    // Tab follows the signal path, then the header.
    juce::Component* const focusOrder[] = { &yinMacro, &yangMacro, &linkKnob, &inputTrim, &mix, &outputTrim, &punish,
                                            &analogFinish, &autoGain, &bypass, &quality, &presetBrowser, &savePreset, &skinSelector };
    int focusIndex = 0;
    for (auto* control : focusOrder)
        control->setExplicitFocusOrder(++focusIndex);
}

void YinYengAudioProcessorEditor::bindParameters() {
    auto& state = processor.parameters;
    yinAttachment    = std::make_unique<SliderAttachment>(state, yinyeng::params::kYin, yinMacro);
    yangAttachment   = std::make_unique<SliderAttachment>(state, yinyeng::params::kYang, yangMacro);

    // Slider attachments repaint only the slider itself. The taiji emblem lives in
    // the editor's own paint(), between the two macros, so it needs an explicit
    // invalidation whenever a macro value moves (drag, automation or preset load).
    yinMacro.onValueChange  = [this] { syncLinkedYang(); repaintEmblem(); };
    yangMacro.onValueChange = [this] { repaintEmblem(); };

    inputAttachment  = std::make_unique<SliderAttachment>(state, yinyeng::params::kInput, inputTrim);
    mixAttachment    = std::make_unique<SliderAttachment>(state, yinyeng::params::kMix, mix);
    outputAttachment = std::make_unique<SliderAttachment>(state, yinyeng::params::kOutput, outputTrim);
    qualityAttachment = std::make_unique<ComboBoxAttachment>(state, yinyeng::params::kQuality, quality);
    autoGainAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kAutoGain, autoGain);
    analogFinishAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kAnalogFinish, analogFinish);
    bypassAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kBypass, bypass);
    punishAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kPunish, punish);

    linkAttachment = std::make_unique<ButtonAttachment>(state, yinyeng::params::kLink, linkKnob);
    syncLinkedYang();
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
    yinMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, macroReadoutWidth, macroReadoutHeight);
    yangMacro.setTextBoxStyle(juce::Slider::TextBoxBelow, false, macroReadoutWidth, macroReadoutHeight);
    for (auto* anySlider : { &yinMacro, &yangMacro, &mix, &inputTrim, &outputTrim })
        anySlider->updateText();
    bindMacroTextBoxes();
}

void YinYengAudioProcessorEditor::connectCallbacks() {
    yinMacro.addKeyListener(&yinWatcher);
    yangMacro.addKeyListener(&yangWatcher);
    yinMacro.onDragStart  = [this] { showMacroReadout(0); };
    yinMacro.onDragEnd    = [this] { showMacroReadout(0); };
    yangMacro.onDragStart = [this] { showMacroReadout(1); };
    yangMacro.onDragEnd   = [this] { showMacroReadout(1); };

    presetBrowser.onChange = [this] {
        const auto selectedId = presetBrowser.getSelectedId();
        if (selectedId >= userPresetIdBase) {
            const auto userIndex = selectedId - userPresetIdBase;
            if (userIndex < userPresetNames.size()
                && processor.loadUserPreset(userPresetNames[userIndex])) {
                // The browser now follows the user entry, not the stale factory
                // index. It is updated to a sentinel (not left at the previous
                // program) so the refresh timer sees no mismatch and leaves the
                // user selection alone, and so a later factory pick is not
                // skipped as "already selected".
                sentinelFactoryGeneration = processor.getFactoryPresetGeneration();
                lastProgram = userPresetSentinel;
            }
            return;
        }
        const auto index = selectedId - 1;
        if (index >= 0 && index < processor.getNumPrograms() && index != lastProgram) {
            lastProgram = index;
            processor.setCurrentProgram(index);
        }
    };
    savePreset.onClick = [this] { promptSaveUserPreset(); };
    skinSelector.onChange = [this] { applySkinFromSelector(); };
}

bool YinYengAudioProcessorEditor::MacroInputWatcher::keyPressed(
    const juce::KeyPress& key, juce::Component*) {
    // Only these keys move a rotary slider; anything else would show the percentage with no movement.
    const auto code = key.getKeyCode();
    if (!key.getModifiers().isAnyModifierKeyDown()
        && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey
            || code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey))
        owner.showMacroReadout(macroIndex);
    return false;
}

void YinYengAudioProcessorEditor::bindMacroTextBoxes() {
    juce::Slider* macros[2] = { &yinMacro, &yangMacro };
    for (int i = 0; i < 2; ++i) {
        if (auto* label = sliderTextBox(*macros[i])) {
            label->onEditorShow = [this, i] { showMacroReadout(i); };
            label->onEditorHide = [this, i, label, slider = macros[i]] {
                showMacroReadout(i);
                // Otherwise focus stays on the box after it fades, with no focus ring on the knob.
                if (label->hasKeyboardFocus(true))
                    slider->grabKeyboardFocus();
            };
        }
    }
    updateMacroReadouts(false);
}

void YinYengAudioProcessorEditor::showMacroReadout(int macroIndex) {
    auto& slider = macroIndex == 0 ? yinMacro : yangMacro;
    if (!slider.isEnabled())
        return;
    macroReadoutFrames[static_cast<std::size_t>(macroIndex)] = readoutHoldFrames;
    if (auto* label = sliderTextBox(slider)) {
        label->setAlpha(1.0f);
        label->setInterceptsMouseClicks(true, true);
    }
}

void YinYengAudioProcessorEditor::updateMacroReadouts(bool advanceFade) {
    juce::Slider* macros[2] = { &yinMacro, &yangMacro };
    for (int i = 0; i < 2; ++i) {
        auto* label = sliderTextBox(*macros[i]);
        if (label == nullptr)
            continue;
        auto& frames = macroReadoutFrames[static_cast<std::size_t>(i)];
        if (macros[i]->getThumbBeingDragged() >= 0 || label->isBeingEdited())
            frames = readoutHoldFrames;
        else if (advanceFade && frames > 0)
            --frames;
        const auto alpha = juce::jlimit(0.0f, 1.0f,
                                        static_cast<float>(frames) / static_cast<float>(readoutFadeFrames));
        if (std::abs(label->getAlpha() - alpha) > 1.0e-4f)
            label->setAlpha(alpha);
        // Alpha hides the box but not its hit area, so at rest the clicks must reach the knob.
        label->setInterceptsMouseClicks(alpha > 0.0f, alpha > 0.0f);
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
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, 20);
    slider.setWantsKeyboardFocus(true);
    slider.setRepaintsOnMouseActivity(true);
    slider.setMouseDragSensitivity(220);
    slider.setVelocityBasedMode(false);
    slider.setDoubleClickReturnValue(true, 0.0);
    slider.getProperties().set("macroRole", macroRole);
    addAndMakeVisible(slider);
}

juce::Font YinYengAudioProcessorEditor::captionFontFor(const Caption& caption) const {
    return lookAndFeel.captionFont(caption.size, true);
}

// Timer-driven because presets and automation change the toggle without a click.
void YinYengAudioProcessorEditor::syncLinkedYang() {
    const auto linked = linkKnob.getToggleState();
    yangMacro.setEnabled(!linked);
    // The stored YANG value stays put for unlinking; only the drawn knob follows YIN.
    const auto position = linked ? static_cast<float>(yinMacro.valueToProportionOfLength(yinMacro.getValue())) : -1.0f;
    if (position != lookAndFeel.getLinkedYangPosition()) {
        lookAndFeel.setLinkedYangPosition(position);
        yangMacro.repaint();
        repaintEmblem();
    }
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

void YinYengAudioProcessorEditor::repaintEmblem() {
    const auto area = layout.emblemRepaintArea();
    if (!area.isEmpty())
        repaint(area);
}

void YinYengAudioProcessorEditor::buildPresetBrowser() {
    presetBrowser.clear(juce::dontSendNotification);
    const auto presets = yinyeng::presets::all();
    auto lastCategory = static_cast<int>(-1);
    presetItemCount = 0;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto category = static_cast<int>(presets[i].category);
        if (category != lastCategory) {
            lastCategory = category;
            const char* headings[] = { "VOCAL", "DRUM", "BUS", "INSTRUMENT", "CREATIVE" };
            const auto index = juce::jlimit(0, 4, category);
            presetBrowser.addSectionHeading(headings[index]);
        }
        presetBrowser.addItem(processor.getProgramName(static_cast<int>(i)), static_cast<int>(i) + 1);
        ++presetItemCount;
    }

    userPresetNames = processor.listUserPresets();
    if (!userPresetNames.isEmpty()) {
        presetBrowser.addSectionHeading("USER");
        for (int i = 0; i < userPresetNames.size(); ++i)
            presetBrowser.addItem(userPresetNames[i], userPresetIdBase + i);
    }
}

void YinYengAudioProcessorEditor::buildSkinSelector() {
    skinSelector.clear(juce::dontSendNotification);
    skinSelector.addItemList({ "KILN PAPER", "YIN YANG", "CRYO MAGMA", "LACQUER" }, 1);
    skinSelector.setSelectedId(static_cast<int>(lookAndFeel.getSkin()) + 1,
                               juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::applySkinFromSelector() {
    const auto selected = juce::jlimit(1, 4, skinSelector.getSelectedId());
    lookAndFeel.setSkin(static_cast<YinYengLookAndFeel::Skin>(selected - 1));
    // A skin is an editor-only preference, so it deliberately does not enter
    // APVTS state or alter the audio processor's parameter contract.
    compensationReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().porcelain);
    inputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yinTint);
    outputReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().yangTint);
    deltaReadout.setColour(juce::Label::textColourId, lookAndFeel.getPalette().muted);
    for (auto* slider : { &yinMacro, &yangMacro, &inputTrim, &mix, &outputTrim }) {
        slider->setTextBoxStyle(slider->getTextBoxPosition(), false,
                                slider->getTextBoxWidth(), slider->getTextBoxHeight());
        slider->updateText();
    }
    sendLookAndFeelChange();
    bindMacroTextBoxes();
    repaint();
    for (auto* child : getChildren())
        child->repaint();
}

void YinYengAudioProcessorEditor::refreshPresetSelection() {
    // While a user preset owns the browser, stay put — unless the host changed
    // the factory program, in which case the new program wins and the sentinel
    // must be released so later ticks can track further changes.
    if (lastProgram == userPresetSentinel) {
        if (processor.getFactoryPresetGeneration() == sentinelFactoryGeneration)
            return;
        lastProgram = -1;
    }
    const auto program = processor.getCurrentProgram();
    // Nothing factory-applied yet: show no selection so the first pick applies.
    if (!processor.isFactoryPresetApplied()) {
        lastProgram = -1;
        presetBrowser.setSelectedId(0, juce::dontSendNotification);
        return;
    }
    if (program == lastProgram)
        return;
    lastProgram = program;
    if (program >= 0 && program < presetItemCount)
        presetBrowser.setSelectedId(program + 1, juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::syncUserPresetList() {
    const auto selectedName = presetBrowser.getText();
    const auto userOwned = lastProgram == userPresetSentinel;
    buildPresetBrowser();
    const auto userIndex = userPresetNames.indexOf(selectedName);
    if (userOwned && userIndex >= 0)
        presetBrowser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
    else
        lastProgram = -1;
    refreshPresetSelection();
}

void YinYengAudioProcessorEditor::saveUserPresetAs(const juce::String& name) {
    processor.saveUserPreset(name);
    buildPresetBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
    // The new save becomes the browser's current entry, exactly like the
    // onChange path: park the factory index on the sentinel so the
    // refresh timer does not snap back to the stale factory entry.
    sentinelFactoryGeneration = processor.getFactoryPresetGeneration();
    lastProgram = userPresetSentinel;
    const auto userIndex = userPresetNames.indexOf(name);
    if (userIndex >= 0)
        presetBrowser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
}

void YinYengAudioProcessorEditor::promptSaveUserPreset() {
    auto* dialog = new juce::AlertWindow("Save user preset",
                                         "Store the current settings as a user preset.",
                                         juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("presetName", "", "Preset name:");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeEditor = juce::Component::SafePointer<YinYengAudioProcessorEditor>(this),
         safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog)](int result) {
            if (result == 0 || safeEditor == nullptr || safeDialog == nullptr)
                return;
            const auto name = safeDialog->getTextEditorContents("presetName").trim();
            if (name.isEmpty())
                return;
            if (!safeEditor->processor.listUserPresets().contains(name)) {
                safeEditor->saveUserPresetAs(name);
                return;
            }
            juce::AlertWindow::showOkCancelBox(
                juce::MessageBoxIconType::WarningIcon, "Overwrite user preset",
                "A user preset named \"" + name + "\" already exists. Overwrite it?",
                "Overwrite", "Cancel", safeEditor,
                juce::ModalCallbackFunction::create(
                    [safeEditor, name](int overwrite) {
                        if (overwrite != 0 && safeEditor != nullptr)
                            safeEditor->saveUserPresetAs(name);
                    }));
        }), true);
}

void YinYengAudioProcessorEditor::timerCallback() {
    if (processor.getUserPresetListGeneration() != seenUserPresetGeneration) {
        seenUserPresetGeneration = processor.getUserPresetListGeneration();
        syncUserPresetList();
    }
    inputMeter.setLevel(processor.getInputPeak());
    outputMeter.setLevel(processor.getOutputPeak());

    // About 6 Hz: numbers changing at the 30 Hz meter rate cannot be read.
    if (--levelReadoutTicks <= 0) {
        levelReadoutTicks = 5;
        const auto inDb = juce::Decibels::gainToDecibels(processor.getInputPeak(), -100.0f);
        const auto outDb = juce::Decibels::gainToDecibels(processor.getOutputPeak(), -100.0f);
        const auto dbText = [](float value) {
            return value <= -60.0f ? juce::String("-- dB") : juce::String(value, 1) + " dB";
        };
        inputReadout.setText("IN " + dbText(inDb), juce::dontSendNotification);
        outputReadout.setText("OUT " + dbText(outDb), juce::dontSendNotification);
        const auto delta = outDb - inDb;
        deltaReadout.setText(juce::String::fromUTF8("\xce\x94 ")
                                 + (inDb <= -60.0f || outDb <= -60.0f
                                        ? juce::String("-- dB")
                                        : (delta >= 0.0f ? "+" : "") + juce::String(delta, 1) + " dB"),
                             juce::dontSendNotification);
    }

    const auto db = processor.getAutoGainCompensationDb();
    const auto safe = std::isfinite(db) ? juce::jlimit(-24.0f, 24.0f, db) : 0.0f;
    compensationReadout.setText(juce::String("MATCH ") + (safe >= 0.0f ? "+" : "")
                                    + juce::String(safe, 1) + " dB",
                                juce::dontSendNotification);
    refreshPresetSelection();
    updateMacroReadouts(true);
    syncLinkedYang();
}

void YinYengAudioProcessorEditor::resized() {
    layout = EditorLayout::compute(getLocalBounds());

    yinMacro.setBounds(layout.yinMacro);
    yangMacro.setBounds(layout.yangMacro);
    linkKnob.setBounds(layout.link);
    inputMeter.setBounds(layout.inputMeter);
    outputMeter.setBounds(layout.outputMeter);
    inputReadout.setBounds(layout.inputReadout);
    outputReadout.setBounds(layout.outputReadout);
    deltaReadout.setBounds(layout.deltaReadout);

    quality.setBounds(layout.quality);
    presetBrowser.setBounds(layout.presetBrowser);
    savePreset.setBounds(layout.savePreset);
    skinSelector.setBounds(layout.skinSelector);

    const std::pair<juce::Slider*, std::size_t> trims[] = { { &inputTrim, 0 }, { &mix, 1 }, { &outputTrim, 2 } };
    for (const auto& [slider, index] : trims) {
        const auto& trim = layout.trims[index];
        slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, trim.textBoxWidth, trim.textBoxHeight);
        slider->setBounds(trim.bounds);
    }

    punish.setBounds(layout.punish);
    analogFinish.setBounds(layout.analogFinish);
    autoGain.setBounds(layout.autoGain);
    bypass.setBounds(layout.bypass);
    compensationReadout.setBounds(layout.compensationReadout);
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    paintBackdrop(g);
    paintHeader(g);
    paintStrip(g);
    if (layout.hasContent()) {
        paintStageFrame(g);
        paintEmblem(g);
        paintMeterScale(g);
    }
    paintCaptions(g);
}

void YinYengAudioProcessorEditor::paintBackdrop(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    const auto bounds = getLocalBounds().toFloat();

    juce::ColourGradient backdrop(palette.slate.brighter(0.04f), bounds.getCentreX(), bounds.getY(),
                                  palette.backdropBottom, bounds.getCentreX(), bounds.getBottom(), false);
    g.setGradientFill(backdrop);
    g.fillRect(bounds);

    // A restrained lacquer-like vignette gives the flat vector surface a more
    // tactile, premium instrument feel without introducing image assets.
    juce::ColourGradient sheen(palette.antiqueGold.withAlpha(0.10f), bounds.getX(), bounds.getY(),
                               juce::Colours::transparentBlack, bounds.getRight() * 0.72f,
                               bounds.getBottom() * 0.42f, true);
    g.setGradientFill(sheen);
    g.fillRect(bounds);

    // The stage is a stretched taiji: ink and paper flow through one S-curve,
    // while the two macro controls act as the opposing poles.  The opacity is
    // intentionally restrained so the mark reads as a product signature rather
    // than a decorative background image.
    if (!layout.stageArea.isEmpty()) {
        const auto yinValue = static_cast<float>(yinMacro.getValue());
        const auto yangValue = static_cast<float>(audibleYang());
        drawTaijiField(g, layout.taijiField(), juce::MathConstants<float>::halfPi, palette, yinValue, yangValue);
    }

    // Soft polar glows behind each macro, coloured by their harmonic family.
    if (layout.hasContent()) {
        const auto glow = [&g](juce::Rectangle<int> area, juce::Colour colour) {
            const auto centre = area.toFloat().getCentre();
            const auto radius = area.getWidth() * 0.95f;
            juce::ColourGradient halo(colour.withAlpha(0.16f), centre.x, centre.y,
                                      juce::Colours::transparentBlack, centre.x + radius, centre.y, true);
            g.setGradientFill(halo);
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        };
        glow(layout.yinMacro, palette.yinTint);
        glow(layout.yangMacro, palette.yangTint);
    }
}

void YinYengAudioProcessorEditor::paintHeader(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    // Header identity: the wordmark is locked to a small taiji stamp so the
    // reference is present even when the editor is collapsed to its minimum.
    auto header = layout.headerArea;
    const auto headerMidY = header.getCentreY() - 5.0f;
    const auto stamp = juce::Rectangle<float>(34.0f, 34.0f)
                           .withCentre({ header.getX() + 18.0f, headerMidY });
        drawTaiji(g, stamp, juce::MathConstants<float>::halfPi, palette,
                  static_cast<float>(yinMacro.getValue()), static_cast<float>(audibleYang()));

    const auto wordmarkFont = lookAndFeel.titleFont(textWordmark);
    g.setColour(palette.porcelain);
    g.setFont(wordmarkFont);
    g.drawFittedText("YIN & YENG", header.withTrimmedLeft(48).withY(juce::roundToInt(headerMidY - 19.0f)).withHeight(38),
                     juce::Justification::centredLeft, 1);

    // Vermilion name seal after the wordmark, the one saturated accent on the sheet.
    const auto seal = juce::Rectangle<float>(20.0f, 36.0f)
                          .withCentre({ header.getX() + 48.0f + juce::GlyphArrangement::getStringWidth(wordmarkFont, "YIN & YENG") + 24.0f,
                                        headerMidY });
    g.setColour(palette.vermilion.withAlpha(0.92f));
    g.fillRoundedRectangle(seal, radiusSmall);
    g.setColour(palette.yangPaper);
    g.setFont(lookAndFeel.titleFont(textBody));
    drawVerticalText(g, juce::String::fromUTF8("陰陽"), seal.getCentre(), 15.0f);

    // A ruled line under the header with a deliberate break, as on a mounted scroll.
    {
        const auto rule = palette.antiqueGold.withAlpha(0.55f);
        const auto left = static_cast<float>(layout.headerArea.getX());
        const auto right = static_cast<float>(layout.headerArea.getRight());
        const auto headerY = static_cast<float>(layout.headerArea.getBottom()) + 6.0f;
        const auto gapX = left + (right - left) * 0.70f;
        g.setColour(rule);
        g.fillRect(left, headerY - 1.0f, 96.0f, 2.0f);
        g.fillRect(left, headerY, gapX - left, 1.0f);
        g.fillRect(gapX + 28.0f, headerY, right - gapX - 28.0f, 1.0f);
    }
}

void YinYengAudioProcessorEditor::paintStrip(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    // Strip modules: one surface, one radius, lit from the top left like the knobs.
    for (std::size_t i = 0; i < layout.stripModules.size(); ++i) {
        const auto module = layout.stripModules[i].toFloat().reduced(0.5f);
        g.setColour(palette.slate.brighter(0.08f).withAlpha(0.60f));
        g.fillRoundedRectangle(module, radiusMedium);
        g.setGradientFill(juce::ColourGradient(palette.yangPaper.withAlpha(0.45f),
                                               module.getTopLeft(), palette.ink.withAlpha(0.30f),
                                               module.getBottomRight(), false));
        g.drawRoundedRectangle(module, radiusMedium, 1.0f);
    }
}

void YinYengAudioProcessorEditor::paintStageFrame(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    // Geon-gon-gam-ri, laid out as on the Taegukgi: geon upper left, gam
    // upper right, ri lower left, gon lower right, each turned to face the
    // centre. The stage corners carry them as a frame for the whole
    // instrument, so the taiji at the centre reads as the heart of it.
    struct Gwae { const char* bits; float angle; }; // angle in turns of pi, clockwise from up
    static const Gwae gwae[4] = { { "111", -0.25f }, { "010", 0.25f },
                                  { "000", 0.75f }, { "101", -0.75f } };
    {
        const auto glyphHalf = layout.gwaeHalf();
        const auto corners = layout.gwaeCorners();
        // Raised gilt bars: drop shadow, lit upper edge, then a metal face lit from the top left.
        for (int i = 0; i < 4; ++i) {
            const auto corner = corners[i];
            const auto glyph = trigramGlyph(glyphHalf, gwae[i].bits)
                                   .createPathWithRoundedCorners(glyphHalf * 0.06f);
            const auto place = juce::AffineTransform::rotation(gwae[i].angle * juce::MathConstants<float>::pi)
                                   .translated(corner);
            g.setColour(palette.ink.withAlpha(0.75f));
            g.fillPath(glyph, place.translated(1.2f, 1.8f));
            g.setColour(palette.antiqueGold.brighter(0.9f));
            g.fillPath(glyph, place.translated(-0.5f, -0.7f));
            g.setGradientFill(juce::ColourGradient(palette.antiqueGold.brighter(0.25f),
                                                   corner.x - glyphHalf, corner.y - glyphHalf,
                                                   palette.antiqueGold.darker(0.75f),
                                                   corner.x + glyphHalf, corner.y + glyphHalf, false));
            g.fillPath(glyph, place);
        }
    }

    // Pillar couplets down the stage edges, between the corner gwae: the
    // family in its own tint, its harmonic order (odd / even) beneath.
    {
        const auto glyphHalf = layout.gwaeHalf();
        const auto corners = layout.gwaeCorners();
        const auto big = glyphHalf * 1.25f;
        const auto small = juce::jmax(11.0f, glyphHalf * 0.62f);
        const auto centreY = static_cast<float>(layout.stageArea.getCentreY());
        const auto top = centreY - big * 0.5f - 12.0f;
        const auto bottom = centreY + big * 0.5f + small + 16.0f;
        const auto reach = glyphHalf * 1.8f;
        struct Pillar { float x; const char* family; const char* order; juce::Colour tint; };
        for (const auto& pillar : { Pillar { corners[0].x, "陰", "奇", palette.yinTint },
                                    Pillar { corners[1].x, "陽", "偶", palette.yangTint } }) {
            g.setColour(pillar.tint.withAlpha(0.90f));
            g.setFont(lookAndFeel.titleFont(big));
            drawVerticalText(g, juce::String::fromUTF8(pillar.family), { pillar.x, centreY }, big);
            g.setColour(palette.muted);
            g.setFont(lookAndFeel.titleFont(small));
            drawVerticalText(g, juce::String::fromUTF8(pillar.order),
                             { pillar.x, centreY + big * 0.5f + 6.0f + small * 0.5f }, small);
            g.setColour(palette.antiqueGold.withAlpha(0.45f));
            g.fillRect(pillar.x - 0.5f, corners[0].y + reach, 1.0f, juce::jmax(0.0f, top - corners[0].y - reach));
            g.fillRect(pillar.x - 0.5f, bottom, 1.0f, juce::jmax(0.0f, corners[3].y - reach - bottom));
        }
    }
}

// Central taiji emblem between the two macros. This is the live balance
// seal; the watermark is its larger, structural echo.
void YinYengAudioProcessorEditor::paintEmblem(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    const auto emblem = layout.emblemArea;
    const auto side = emblem.getWidth();
    // A soft aura and a cast shadow lift the emblem off the stage.
    const auto centre = emblem.getCentre();
    juce::ColourGradient aura(palette.antiqueGold.withAlpha(0.26f), centre.x, centre.y,
                              palette.antiqueGold.withAlpha(0.0f), centre.x + side * 0.66f, centre.y, true);
    g.setGradientFill(aura);
    g.fillEllipse(emblem.expanded(side * 0.16f));
    juce::Path disc;
    disc.addEllipse(emblem);
    juce::DropShadow(palette.ink.withAlpha(0.45f), juce::roundToInt(side * 0.07f),
                     { juce::roundToInt(side * 0.02f), juce::roundToInt(side * 0.035f) }).drawForPath(g, disc);

    const auto balance = static_cast<float>(audibleYang() - yinMacro.getValue());
    const auto turn = balance * juce::MathConstants<float>::halfPi;
    drawTaiji(g, emblem, turn, palette,
             static_cast<float>(yinMacro.getValue()), static_cast<float>(audibleYang()));
    g.setGradientFill(juce::ColourGradient(palette.antiqueGold.brighter(0.9f), emblem.getTopLeft(),
                                           palette.antiqueGold.darker(0.75f), emblem.getBottomRight(), false));
    g.drawEllipse(emblem.reduced(1.0f), 2.0f);

    // Balance gauge over the top half: the marker turns exactly as far as the taiji does.
    const auto gaugeRadius = side * 0.535f;
    const auto arc = [&](float from, float to, juce::Colour colour, float width) {
        juce::Path path;
        path.addCentredArc(centre.x, centre.y, gaugeRadius, gaugeRadius, 0.0f, from, to, true);
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc(-juce::MathConstants<float>::halfPi, 0.0f, palette.yinTrack, 3.0f);
    arc(0.0f, juce::MathConstants<float>::halfPi, palette.yangTrack, 3.0f);
    const auto lean = balance < 0.0f ? palette.yinTint : palette.yangTint;
    if (std::abs(balance) > 0.005f)
        arc(juce::jmin(0.0f, turn), juce::jmax(0.0f, turn), lean, 4.0f);
    const auto marker = centre + juce::Point<float>(std::sin(turn), -std::cos(turn)) * gaugeRadius;
    g.setColour(palette.porcelain);
    g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(marker));
    g.setColour(palette.slate);
    g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(marker));

    g.setColour(palette.muted);
    g.setFont(lookAndFeel.captionFont(textCaption, true));
    g.drawFittedText("BALANCE", layout.balanceArea, juce::Justification::centred, 1);
    g.setColour(bypass.getToggleState() || std::abs(balance) < 0.005f ? palette.porcelain : lean);
    g.setFont(lookAndFeel.captionFont(textValue, true));
    g.drawFittedText(balanceText(), layout.balanceValueArea, juce::Justification::centred, 1);
}

void YinYengAudioProcessorEditor::paintMeterScale(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    // Each meter carries its dB scale on the outer side only, on its own mapping.
    g.setColour(palette.muted);
    g.setFont(lookAndFeel.captionFont(textCaption, false));
    for (const auto db : { 0, -12, -24, -36, -48, -60 }) {
        const auto y = static_cast<float>(layout.inputMeter.getY()) + inputMeter.yForDb(static_cast<float>(db));
        const auto row = juce::Rectangle<float>(0.0f, y - 7.0f, 28.0f, 14.0f);
        g.drawText(juce::String(db), row.withRightX(static_cast<float>(layout.inputMeter.getX()) - 3.0f),
                   juce::Justification::centredRight, false);
        g.drawText(juce::String(db), row.withX(static_cast<float>(layout.outputMeter.getRight()) + 3.0f),
                   juce::Justification::centredLeft, false);
    }
}

void YinYengAudioProcessorEditor::paintCaptions(juce::Graphics& g) {
    const auto& palette = lookAndFeel.getPalette();
    for (const auto& caption : layout.captions) {
        auto captionColour = palette.muted;
        switch (caption.role) {
            case Caption::Role::plain: break;
            case Caption::Role::yin: captionColour = palette.yinTint.withAlpha(0.90f); break;
            case Caption::Role::yinHarmonics: captionColour = palette.yinTint.withAlpha(0.82f); break;
            case Caption::Role::yang: captionColour = palette.yangTint.withAlpha(0.92f); break;
            case Caption::Role::yangHarmonics: captionColour = palette.yangTint.withAlpha(0.84f); break;
        }
        g.setColour(captionColour);
        g.setFont(captionFontFor(caption));
        g.drawFittedText(caption.text, caption.area,
                         caption.centred ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
