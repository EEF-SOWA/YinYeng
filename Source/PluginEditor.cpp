#include "PluginEditor.h"
#include "UI/EditorDrawing.h"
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

bool sameParams(const HarmonicPreview::Params& a, const HarmonicPreview::Params& b) noexcept {
    return juce::approximatelyEqual(a.yin, b.yin) && juce::approximatelyEqual(a.yang, b.yang)
        && juce::approximatelyEqual(a.inputDb, b.inputDb) && juce::approximatelyEqual(a.mix, b.mix)
        && juce::approximatelyEqual(a.outputDb, b.outputDb) && a.punish == b.punish
        && a.analogFinish == b.analogFinish && a.bypassed == b.bypassed;
}
} // namespace

//==============================================================================
YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p),
      presetBrowserController(p, *this, presetBrowser, savePreset) {
    setOpaque(true);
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
    connectCallbacks();
    presetBrowserController.refreshSelection();

    setResizable(true, true);
    setResizeLimits(820, 560, 1180, 760);
    getConstrainer()->setFixedAspectRatio(0.0);
    setSize(820, 560);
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

    presetBrowser.setComponentID("presetBrowser");
    presetBrowser.setTitle("Preset browser");
    presetBrowser.setTooltip("Factory presets grouped by source, plus your saved user presets under USER.");
    presetBrowser.setWantsKeyboardFocus(true);
    presetBrowser.setTextWhenNothingSelected("SELECT PRESET");
    addAndMakeVisible(presetBrowser);
    presetBrowserController.initialise();

    savePreset.setComponentID("savePreset");
    savePreset.setTitle("Save user preset");
    savePreset.setTooltip("Store the current settings as a user preset. Saved presets appear under USER and travel with the session.");
    savePreset.setWantsKeyboardFocus(true);
    addAndMakeVisible(savePreset);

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
                                            &analogFinish, &autoGain, &quality, &presetBrowser, &savePreset, &bypass };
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
    // Seed from the restored value so opening above 0 dB and lowering it still repaints the caption.
    tapeCaptionShown = outputTrim.getValue() > 0.05;
    qualityAttachment = std::make_unique<ComboBoxAttachment>(state, yinyeng::params::kQuality, quality);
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
    presetBrowserController.connect();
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
    syncLinkedYang();
    refreshOutputTapeCaption();
    refreshMatchReadout();
    refreshPreview();
}

void YinYengAudioProcessorEditor::resized() {
    const auto* previous = layout.hasContent() ? layout.metrics : nullptr;
    layout = EditorLayout::compute(getLocalBounds());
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
    presetBrowser.setBounds(layout.presetBrowser);
    savePreset.setBounds(layout.savePreset);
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
    EditorDrawing::State state;
    state.yin = yinMacro.getValue();
    state.yang = audibleYang();
    state.bypassed = bypass.getToggleState();
    state.punish = punish.getToggleState();
    state.analogFinish = analogFinish.getToggleState();
    state.inputDb = inputTrim.getValue();
    state.mix = mix.getValue();
    state.outputDb = outputTrim.getValue();
    state.preview = previewSnapshot;
    state.balanceText = balanceText();
    EditorDrawing(g, lookAndFeel, layout, state).paint();
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
