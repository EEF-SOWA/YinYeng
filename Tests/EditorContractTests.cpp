#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "../Source/UI/EditorDrawing.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

struct EditorTestAccess {
    static void tick(YinYengAudioProcessorEditor& editor) { editor.timerCallback(); }
    static void saveAs(YinYengAudioProcessorEditor& editor, const juce::String& name) {
        editor.presetBrowserController.saveAs(name);
    }
    static const auto& captions(const YinYengAudioProcessorEditor& editor) { return editor.layout.captions; }
    static juce::Rectangle<int> stageArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.stageArea; }
    static float linkedYangPosition(const YinYengAudioProcessorEditor& editor) { return editor.lookAndFeel.getLinkedYangPosition(); }
    static juce::Rectangle<int> headerArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.headerArea; }
    static juce::Rectangle<int> stripArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.stripArea; }
    static juce::Rectangle<int> balanceEmblem(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceEmblem; }
    static juce::Rectangle<int> balanceCaption(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceArea; }
    static juce::Rectangle<int> balanceValue(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceValueArea; }
    static juce::Rectangle<int> balanceBar(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceBar; }
    static juce::String balanceText(const YinYengAudioProcessorEditor& editor) { return editor.balanceText(); }
    static juce::Rectangle<int> wordmarkArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.wordmarkArea; }
    static juce::Rectangle<int> centreColumn(const YinYengAudioProcessorEditor& editor) { return editor.layout.centreColumn; }
    static int stripDividerX(const YinYengAudioProcessorEditor& editor) { return editor.layout.stripDividerX; }
    static int matchDividerX(const YinYengAudioProcessorEditor& editor) { return editor.layout.matchDividerX; }
    static constexpr int readoutHoldTicks = YinYengAudioProcessorEditor::readoutHoldFrames;
    static void pressKeyOnYang(YinYengAudioProcessorEditor& editor, const juce::KeyPress& key) {
        editor.yangWatcher.keyPressed(key, nullptr);
    }
};

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Records the areas the editor asks its peer to redraw, so we can assert that a
// macro value change actually invalidates the editor-painted balance gauge.
struct InvalidationRecorder final : juce::CachedComponentImage {
    std::vector<juce::Rectangle<int>> areas;
    bool all = false;

    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { all = true; return true; }
    bool invalidate(const juce::Rectangle<int>& area) override { areas.push_back(area); return true; }
    void releaseResources() override {}

    void reset() { areas.clear(); all = false; }

    bool covers(juce::Rectangle<int> target) const {
        if (all)
            return true;
        for (const auto& area : areas)
            if (area.intersects(target))
                return true;
        return false;
    }
};

juce::Component* findByIdRecursive(juce::Component& root, const juce::String& id) {
    for (auto* child : root.getChildren()) {
        if (child->getComponentID() == id)
            return child;
        if (auto* found = findByIdRecursive(*child, id))
            return found;
    }
    return nullptr;
}

void collectVisibleLeaves(juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        if (child->getComponentID().isNotEmpty())
            out.push_back(child);
        collectVisibleLeaves(*child, out);
    }
}

const std::vector<juce::String>& requiredIds() {
    static const std::vector<juce::String> ids {
        "yinMacro", "yangMacro", "input", "mix", "output", "autoGain", "quality",
        "analogFinish", "bypass", "link", "punish", "presetBrowser", "inputMeter", "outputMeter", "compensationReadout",
        "inputReadout", "outputReadout", "deltaReadout"
    };
    return ids;
}

void testEditorExposesEveryRequiredControlAtAllSizes() {
    const std::vector<juce::Point<int>> sizes { { 820, 560 }, { 980, 640 }, { 1180, 760 } };
    for (const auto& size : sizes) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        for (const auto& id : requiredIds()) {
            auto* component = findByIdRecursive(editor, id);
            require(component != nullptr, "editor is missing a required component ID");
            require(component->isVisible(), "a required editor component is not visible");
            const auto bounds = component->getBounds();
            require(bounds.getWidth() > 0 && bounds.getHeight() > 0,
                    "a required editor component has an empty layout");
            const auto onScreen = editor.getLocalArea(component->getParentComponent(), bounds);
            require(editor.getLocalBounds().contains(onScreen),
                    "a required editor component is clipped by the editor bounds");
        }
    }
}

// 820x560 is the default size; AUTO GAIN once shrank there to a 30 px lamp with no caption.
void testAutoGainKeepsItsCaptionAtAllSizes() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 944, 620 }, { 979, 640 }, { 980, 640 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();
        auto* autoGain = findByIdRecursive(editor, "autoGain");
        auto* analog = findByIdRecursive(editor, "analogFinish");
        require(autoGain != nullptr && analog != nullptr, "toggle pills are missing");
        require(autoGain->getWidth() >= 96, "AUTO GAIN is too narrow for its caption");
        require(analog->getRight() < autoGain->getX(), "ANALOG overlaps AUTO GAIN");
    }
}

// The pill carries the name on its own now, so an unsqueezed caption is part of the contract.
void testToggleCaptionsFitTheirPills() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 980, 640 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        const auto* lookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&editor.getLookAndFeel());
        require(lookAndFeel != nullptr, "the editor lost its look and feel");
        for (const auto* id : { "punish", "analogFinish", "autoGain", "bypass", "link" }) {
            auto* toggle = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, id));
            require(toggle != nullptr, "a toggle is missing");
            require(toggle->getButtonText().isNotEmpty(), "a toggle has no caption");
            require(juce::GlyphArrangement::getStringWidth(lookAndFeel->captionFont(11.0f, true), toggle->getButtonText())
                        <= static_cast<float>(YinYengLookAndFeel::toggleTextArea(*toggle).toNearestInt().getWidth()),
                    "a toggle caption is squeezed inside its pill");
        }
    }
}

// Every knob is followed by its own value box, so a value can be typed without the mouse.
void testTabVisitsEveryControlAndValueBoxInOrder() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    const std::vector<juce::String> expected { "yinMacro", "yinMacro value", "yangMacro", "yangMacro value", "link",
                                               "input", "input value", "mix", "mix value", "output", "output value",
                                               "punish", "analogFinish", "autoGain", "quality",
                                               "presetBrowser", "savePreset", "bypass" };
    std::vector<juce::String> visited;
    for (auto* component : editor.createKeyboardFocusTraverser()->getAllComponents(&editor)) {
        auto* slider = dynamic_cast<juce::Slider*>(component->getParentComponent());
        const auto isValueBox = slider != nullptr && dynamic_cast<juce::Label*>(component) != nullptr;
        visited.push_back(isValueBox ? slider->getComponentID() + " value" : component->getComponentID());
    }
    require(visited == expected, "Tab does not visit the controls and value boxes in order");
}

void testMacrosStayEqualAndBalancedAcrossSizes() {
    const std::vector<juce::Point<int>> sizes { { 820, 560 }, { 980, 640 }, { 1180, 760 } };
    for (const auto& size : sizes) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        auto* yin = findByIdRecursive(editor, "yinMacro");
        auto* yang = findByIdRecursive(editor, "yangMacro");
        require(yin != nullptr && yang != nullptr, "macro controls are missing");
        require(yin->getWidth() == yang->getWidth() && yin->getHeight() == yang->getHeight(),
                "Yin and Yang macros are not the same size");
        const auto yinRotary = dynamic_cast<juce::Slider*>(yin)->getRotaryParameters();
        const auto yangRotary = dynamic_cast<juce::Slider*>(yang)->getRotaryParameters();
        require(yinRotary.startAngleRadians < yinRotary.endAngleRadians
                    && yangRotary.startAngleRadians == yinRotary.startAngleRadians
                    && yangRotary.endAngleRadians == yinRotary.endAngleRadians,
                "the Yin and Yang macros do not turn the same way");
        require(yin->getWidth() >= size.x / 5, "macros are too small to be the visual centre");

        const auto yinBounds = editor.getLocalArea(yin->getParentComponent(), yin->getBounds());
        const auto yangBounds = editor.getLocalArea(yang->getParentComponent(), yang->getBounds());
        require(!yinBounds.intersects(yangBounds), "the two macros overlap");
        const auto leftGap = yinBounds.getX();
        const auto rightGap = size.x - yangBounds.getRight();
        require(std::abs(leftGap - rightGap) <= 2, "the macro pair is not horizontally balanced");
        require(yinBounds.getY() == yangBounds.getY(), "the macros are not vertically aligned");
    }
}

void testNoVisibleControlsOverlap() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 820, 760 }, { 980, 640 }, { 1180, 560 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        std::vector<juce::Component*> leaves;
        collectVisibleLeaves(editor, leaves);
        require(leaves.size() >= requiredIds().size(), "editor exposes fewer identified controls than required");
        for (std::size_t a = 0; a < leaves.size(); ++a) {
            for (std::size_t b = a + 1; b < leaves.size(); ++b) {
                if (leaves[a]->isParentOf(leaves[b]) || leaves[b]->isParentOf(leaves[a]))
                    continue;
                const auto first = editor.getLocalArea(leaves[a]->getParentComponent(), leaves[a]->getBounds());
                const auto second = editor.getLocalArea(leaves[b]->getParentComponent(), leaves[b]->getBounds());
                require(!first.intersects(second), "two identified editor controls overlap at a supported size");
            }
        }
    }
}

void testCaptionsAndLinkStayClearAtEverySize() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 980, 640 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        std::vector<juce::Component*> leaves;
        collectVisibleLeaves(editor, leaves);
        const auto& captions = EditorTestAccess::captions(editor);
        for (std::size_t a = 0; a < captions.size(); ++a) {
            for (auto* leaf : leaves)
                require(!captions[a].area.intersects(editor.getLocalArea(leaf->getParentComponent(), leaf->getBounds())),
                        "a caption overlaps a control");
            for (std::size_t b = a + 1; b < captions.size(); ++b)
                require(!captions[a].area.intersects(captions[b].area), "two captions overlap");
        }

        auto* yin = findByIdRecursive(editor, "yinMacro");
        auto* yang = findByIdRecursive(editor, "yangMacro");
        auto* link = findByIdRecursive(editor, "link");
        require(yin != nullptr && yang != nullptr && link != nullptr, "macro or link control is missing");
        require(link->getX() >= yin->getRight() && link->getRight() <= yang->getX(), "the LINK control left the centre column");
        auto* inMeter = findByIdRecursive(editor, "inputMeter");
        auto* outMeter = findByIdRecursive(editor, "outputMeter");
        require(inMeter != nullptr && outMeter != nullptr, "a meter is missing");
        require(inMeter->getX() >= yin->getRight() && outMeter->getRight() <= yang->getX(), "a meter left the centre column");
        require(inMeter->getHeight() >= 80, "the meters are too short to read");
        require(!link->getBounds().intersects(EditorTestAccess::balanceCaption(editor))
                    && !link->getBounds().intersects(EditorTestAccess::balanceValue(editor))
                    && !link->getBounds().intersects(EditorTestAccess::balanceBar(editor)),
                "the LINK control covers the balance gauge");
    }
}

void testHeaderControlsShareOneRow() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 820, 760 }, { 980, 640 }, { 1180, 560 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();
        const auto header = EditorTestAccess::headerArea(editor);
        const auto wordmark = EditorTestAccess::wordmarkArea(editor);
        require(header.contains(wordmark), "the wordmark left the header");
        auto* reference = findByIdRecursive(editor, "quality");
        require(reference != nullptr, "QUALITY is missing");
        auto previousRight = wordmark.getRight();
        for (const auto* id : { "quality", "presetBrowser", "savePreset", "bypass" }) {
            auto* control = findByIdRecursive(editor, id);
            require(control != nullptr, "a header control is missing");
            const auto bounds = control->getBounds();
            require(header.contains(bounds), "a header control left the header");
            require(bounds.getX() >= previousRight, "a header control overlaps the wordmark or its predecessor");
            require(bounds.getHeight() == reference->getHeight() && bounds.getY() == reference->getY(),
                    "the header controls are not on one row");
            previousRight = bounds.getRight();
        }
        auto* preset = findByIdRecursive(editor, "presetBrowser");
        require(preset != nullptr && preset->getWidth() >= 120, "the preset browser is too narrow to read");
    }
}

void testBalanceGaugeIsClearAndCentred() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 820, 760 }, { 980, 640 }, { 1180, 560 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();
        const auto column = EditorTestAccess::centreColumn(editor);
        const auto emblem = EditorTestAccess::balanceEmblem(editor);
        const auto bar = EditorTestAccess::balanceBar(editor);
        const auto value = EditorTestAccess::balanceValue(editor);
        const auto caption = EditorTestAccess::balanceCaption(editor);
        auto* link = findByIdRecursive(editor, "link");
        require(link != nullptr, "the LINK control is missing");
        require(emblem.getWidth() >= 64 && emblem.getWidth() == emblem.getHeight(), "the balance emblem collapsed");
        require(bar.getWidth() >= 80 && bar.getHeight() >= 4, "the balance bar is too small to read");
        require(column.contains(emblem) && column.contains(caption) && column.contains(value)
                    && column.contains(bar) && column.contains(link->getBounds()),
                "the balance gauge left the centre column");
        require(emblem.getBottom() <= caption.getY() && caption.getBottom() <= value.getY()
                    && value.getBottom() <= bar.getY() && bar.getBottom() <= link->getY(),
                "the balance gauge is not stacked emblem, caption, value, bar, link");
        std::vector<juce::Component*> leaves;
        collectVisibleLeaves(editor, leaves);
        for (auto* leaf : leaves) {
            const auto bounds = editor.getLocalArea(leaf->getParentComponent(), leaf->getBounds());
            require(!bounds.intersects(emblem) && !bounds.intersects(bar)
                        && !bounds.intersects(value) && !bounds.intersects(caption),
                    "a control overlaps the balance gauge");
        }
    }
}

void testStripSharesOnePanel() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 980, 640 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();
        const auto strip = EditorTestAccess::stripArea(editor);
        auto* reference = findByIdRecursive(editor, "autoGain");
        require(reference != nullptr, "AUTO GAIN is missing");
        auto previousRight = 0;
        for (const auto* id : { "punish", "analogFinish", "autoGain" }) {
            auto* control = findByIdRecursive(editor, id);
            require(control != nullptr, "a toggle is missing");
            const auto bounds = control->getBounds();
            require(strip.contains(bounds), "a strip toggle left the strip");
            require(bounds.getWidth() == reference->getWidth() && bounds.getHeight() == reference->getHeight(),
                    "the strip toggles differ in size");
            require(bounds.getHeight() >= 32, "a strip toggle is below the 32 px hit target");
            require(bounds.getY() == reference->getY(), "the strip toggles are not on one row");
            require(bounds.getX() > EditorTestAccess::stripDividerX(editor), "a toggle left its half of the strip");
            if (previousRight != 0)
                require(bounds.getX() > previousRight, "the strip toggles are out of order");
            previousRight = bounds.getRight();
        }
        for (const auto* id : { "input", "mix", "output" }) {
            auto* control = findByIdRecursive(editor, id);
            require(control != nullptr, "a trim is missing");
            require(strip.contains(control->getBounds()), "a trim left the strip");
            require(control->getRight() < EditorTestAccess::stripDividerX(editor), "a trim left its half of the strip");
        }
        auto* match = findByIdRecursive(editor, "compensationReadout");
        require(match != nullptr && strip.contains(match->getBounds()), "MATCH left the strip");
        require(match->getX() > EditorTestAccess::matchDividerX(editor)
                    && reference->getRight() < EditorTestAccess::matchDividerX(editor),
                "MATCH divider does not separate toggles from MATCH");
        auto* trim = findByIdRecursive(editor, "input");
        require(match->getBottom() == trim->getBottom(), "MATCH is not on the trim readout row");
    }
}

void testBalanceTextFollowsTheAudibleMacros() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    auto* link = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "link"));
    auto* bypass = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "bypass"));
    require(yin != nullptr && yang != nullptr && link != nullptr && bypass != nullptr, "a balance control is missing");
    yin->setValue(0.5, juce::sendNotificationSync);
    yang->setValue(0.8, juce::sendNotificationSync);
    require(EditorTestAccess::balanceText(editor) == "YANG +30 %", "the balance does not lean to YANG");
    yang->setValue(0.1, juce::sendNotificationSync);
    require(EditorTestAccess::balanceText(editor) == "YIN +40 %", "the balance does not lean to YIN");
    link->setToggleState(true, juce::sendNotificationSync);
    require(EditorTestAccess::balanceText(editor) == "CENTER", "LINK did not centre the balance");
    bypass->setToggleState(true, juce::sendNotificationSync);
    require(EditorTestAccess::balanceText(editor) == "BYPASSED", "the balance gauge does not report bypass");
}

void testMeterHoldsTheClipIndication() {
    YinYengMeter meter(true);
    meter.setLevel(0.99f);
    require(!meter.isClipping(), "the meter clips below 0 dBFS");
    meter.setLevel(1.0f);
    for (int tick = 0; tick < 20; ++tick)
        meter.setLevel(0.0f);
    require(meter.isClipping(), "the clip indication vanished too soon");
    for (int tick = 0; tick < 10; ++tick)
        meter.setLevel(0.0f);
    require(!meter.isClipping(), "the clip indication never cleared");
}

void testMeterStopsRepaintingInSilence() {
    YinYengMeter meter(true);
    meter.setBounds(0, 0, 16, 200);
    meter.setVisible(true);
    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    meter.setCachedComponentImage(recorder.release());
    const auto repaintsAt = [&](float peak) {
        raw->reset();
        meter.setLevel(peak);
        return raw->all || !raw->areas.empty();
    };
    for (int tick = 0; tick < 10; ++tick)
        require(!repaintsAt(0.0f), "a silent meter keeps repainting");
    require(repaintsAt(1.0f), "a peak did not repaint the meter");
    require(repaintsAt(0.0f), "the meter did not fall after a peak");
    // The peak marker needs about 70 ticks to fall from 0 dBFS; 90 is three seconds at 30 Hz.
    for (int tick = 0; tick < 90; ++tick)
        meter.setLevel(0.0f);
    for (int tick = 0; tick < 10; ++tick)
        require(!repaintsAt(0.0f), "the meter keeps repainting after the peak has fallen");
    meter.setCachedComponentImage(nullptr);
}

void testDarkThemeIsReadable() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    const auto* lookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&editor.getLookAndFeel());
    require(lookAndFeel != nullptr, "the editor lost its look and feel");
    const auto& palette = lookAndFeel->getPalette();
    const auto luminance = [](juce::Colour colour) {
        const auto linear = [](float channel) {
            return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * linear(colour.getFloatRed()) + 0.7152f * linear(colour.getFloatGreen())
             + 0.0722f * linear(colour.getFloatBlue());
    };
    const auto contrast = [&](juce::Colour a, juce::Colour b) {
        const auto la = luminance(a), lb = luminance(b);
        return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
    };
    require(contrast(palette.text, palette.background) >= 4.5f, "the primary text is unreadable");
    require(contrast(palette.textMuted, palette.background) >= 4.5f, "the captions are unreadable");
    require(contrast(palette.textMuted, palette.panel) >= 4.5f, "the strip captions are unreadable");
    require(contrast(palette.yin, palette.background) >= 4.5f, "the YIN accent is unreadable");
    require(contrast(palette.yang, palette.background) >= 4.5f, "the YANG accent is unreadable");
    require(contrast(palette.yang, palette.panel) >= 4.5f, "the YANG accent is unreadable on the strip");
    require(contrast(palette.alert, palette.background) >= 4.5f, "the ALERT accent is unreadable");
    require(palette.yang.getFloatRed() > palette.yang.getFloatGreen()
                && palette.yang.getFloatGreen() > palette.yang.getFloatBlue(),
            "YANG is not warm amber");
}

void testLinkDrivesTheYangKnob() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    editor.resized();
    auto* link = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "link"));
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(link != nullptr && yin != nullptr && yang != nullptr, "a link control is missing");
    require(editor.getComponentAt(link->getBounds().getCentre()) == link, "something covers the LINK button");

    yin->setValue(0.8, juce::sendNotificationSync);
    yang->setValue(0.2, juce::sendNotificationSync);
    link->setToggleState(true, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    require(!yang->isEnabled(), "LINK did not hand the YANG knob over to YIN");
    require(std::abs(EditorTestAccess::linkedYangPosition(editor) - 0.8f) < 1.0e-3f,
            "the linked YANG knob does not draw the YIN position");
    require(std::abs(processor.parameters.getRawParameterValue("yang")->load() - 0.2f) < 1.0e-3f,
            "LINK overwrote the stored YANG value");

    // A preset or host turns LINK off with no click on the button.
    processor.parameters.getParameter("link")->setValueNotifyingHost(0.0f);
    EditorTestAccess::tick(editor);
    require(yang->isEnabled(), "unlinking from the host left the YANG knob disabled");
    require(EditorTestAccess::linkedYangPosition(editor) < 0.0f, "the unlinked YANG knob kept drawing YIN");
}

void testLevelReadoutsFollowThePeaks() {
    YinYengAudioProcessor processor;
    processor.prepareToPlay(48000.0, 256);
    YinYengAudioProcessorEditor editor(processor);
    const auto text = [&](const char* id) {
        auto* label = dynamic_cast<juce::Label*>(findByIdRecursive(editor, id));
        require(label != nullptr, "a level readout is missing");
        return label->getText();
    };
    const auto refresh = [&] {
        for (int tick = 0; tick < 5; ++tick)
            EditorTestAccess::tick(editor);
    };
    refresh();
    require(text("inputReadout") == "IN -- dB", "a silent input did not read as no level");
    require(text("deltaReadout").endsWith("-- dB"), "silence produced a level difference");

    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    for (int block = 0; block < 40; ++block) {
        buffer.clear();
        for (int channel = 0; channel < 2; ++channel)
            buffer.setSample(channel, 128, 0.5f);
        processor.processBlock(buffer, midi);
    }
    refresh();
    require(text("inputReadout") == "IN -6.0 dB", "the input readout does not show the input peak");
    require(text("outputReadout").startsWith("OUT -"), "the output readout does not show a level");
    require(text("deltaReadout").endsWith(" dB") && !text("deltaReadout").contains("--"),
            "the difference readout did not follow the peaks");
}

void testControlsAreAccessibleAndBoundToParameters() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    for (const auto& id : requiredIds()) {
        auto* component = findByIdRecursive(editor, id);
        require(component != nullptr, "editor is missing a required component ID");
        require(component->getTitle().isNotEmpty() || component->getName().isNotEmpty(),
                "a required editor component has no accessible title");
    }

    for (const auto& id : { "yinMacro", "yangMacro", "input", "mix", "output" }) {
        auto* slider = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, id));
        require(slider != nullptr, "a macro or trim control is not a slider");
        require(slider->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag,
                "a rotary control does not use the expected rotary style");
        require(slider->isTextBoxEditable(), "a rotary control does not allow direct text entry");
        require(slider->getWantsKeyboardFocus(), "a rotary control cannot take keyboard focus");
        require(slider->getTooltip().isNotEmpty(), "a rotary control has no tooltip");
    }

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yin != nullptr && yang != nullptr, "macro sliders are missing");
    yin->setValue(0.62, juce::sendNotificationSync);
    yang->setValue(0.41, juce::sendNotificationSync);
    const auto* yinParameter = processor.parameters.getRawParameterValue("yin");
    const auto* yangParameter = processor.parameters.getRawParameterValue("yang");
    require(std::abs(yinParameter->load() - 0.62f) < 1.0e-3f, "Yin macro is not bound to the yin parameter");
    require(std::abs(yangParameter->load() - 0.41f) < 1.0e-3f, "Yang macro is not bound to the yang parameter");

    require(dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "quality")) != nullptr,
            "quality is not a combo box");
    require(dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser")) != nullptr,
            "presetBrowser is not a combo box");
    require(dynamic_cast<juce::Button*>(findByIdRecursive(editor, "autoGain")) != nullptr,
            "autoGain is not a button");
    require(dynamic_cast<juce::Button*>(findByIdRecursive(editor, "bypass")) != nullptr,
            "bypass is not a button");
}

void testLegacyControlsAreGone() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    for (const auto& id : { "algorithm", "yinAlgorithm", "oversampling", "multiband" })
        require(findByIdRecursive(editor, id) == nullptr, "a legacy control survived the redesign");
}

void testPresetBrowserListsTheFactoryBank() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");
    require(browser->getNumItems() >= processor.getNumPrograms(),
            "presetBrowser does not list the full factory bank");
    // A fresh instance has applied no factory preset, so the first pick must apply.
    browser->setSelectedId(1, juce::sendNotificationSync);
    require(processor.isFactoryPresetApplied(), "picking the first factory preset on a fresh instance did nothing");
    require(browser->getSelectedId() == 1, "the first factory pick did not stick");
}

void testFreshEditorShowsNoPresetUntilOneIsApplied() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");
    require(browser->getSelectedId() == 0, "a fresh editor shows a preset that was never applied");

    processor.setCurrentProgram(2);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 3, "an applied factory preset is not shown after a refresh");
}

void testUserPresetListFollowsStateChangesWhileOpen() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");
    const auto has = [&](const juce::String& name) {
        for (int i = 0; i < browser->getNumItems(); ++i)
            if (browser->getItemText(i) == name)
                return true;
        return false;
    };
    require(!has("X"), "setup: the user preset already exists");
    processor.saveUserPreset("X");
    EditorTestAccess::tick(editor);
    require(has("X"), "a user preset saved while the editor was open never showed up");
}

void testSavingAUserPresetSelectsIt() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");
    EditorTestAccess::saveAs(editor, "Y");
    EditorTestAccess::tick(editor);
    require(processor.listUserPresets().contains("Y"), "the user preset was not saved");
    require(browser->getSelectedId() == 1000 && browser->getText() == "Y",
            "the saved user preset is not the browser selection");
}

void testReadoutsUseTheDefaultPalette() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    require(findByIdRecursive(editor, "skinSelector") == nullptr, "the removed skin selector is still exposed");
    const auto* lookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&editor.getLookAndFeel());
    require(lookAndFeel != nullptr, "the editor lost its look and feel");
    require(lookAndFeel->getPalette().background == yinyeng::ui::defaultPalette().background,
            "the editor is not using the single default palette");
    const auto& palette = lookAndFeel->getPalette();
    const auto readoutColour = [&](const char* id) {
        auto* label = dynamic_cast<juce::Label*>(findByIdRecursive(editor, id));
        require(label != nullptr, "a readout label is missing");
        return label->findColour(juce::Label::textColourId);
    };
    require(readoutColour("compensationReadout") == palette.text, "MATCH readout colour drifts from the palette");
    require(readoutColour("inputReadout") == palette.yin, "input readout colour drifts from the palette");
    require(readoutColour("outputReadout") == palette.yang, "output readout colour drifts from the palette");
    require(readoutColour("deltaReadout") == palette.textMuted, "delta readout colour drifts from the palette");
}

// Regression guard: the balance gauge is painted by the editor between the two
// macros. Slider attachments only invalidate the slider bounds, so without an
// explicit repaint the gauge would freeze until an unrelated redraw occurred.
void testMacroChangesInvalidateTheBalance() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    editor.resized();

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yin != nullptr && yang != nullptr, "macro sliders are missing");

    const auto balanceEmblem = EditorTestAccess::balanceEmblem(editor);
    const auto balanceValue = EditorTestAccess::balanceValue(editor);
    const auto balanceBar = EditorTestAccess::balanceBar(editor);
    require(!balanceEmblem.isEmpty() && !balanceValue.isEmpty() && !balanceBar.isEmpty(), "the balance gauge collapsed");

    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());

    raw->reset();
    yin->setValue(0.85, juce::sendNotificationSync);
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(balanceBar),
            "changing yin did not invalidate the balance gauge");

    raw->reset();
    yang->setValue(0.35, juce::sendNotificationSync);
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(balanceBar),
            "changing yang did not invalidate the balance gauge");

    // While linked, YIN drives the YANG knob and the gauge together.
    processor.parameters.getParameter("link")->setValueNotifyingHost(1.0f);
    EditorTestAccess::tick(editor);
    raw->reset();
    yin->setValue(0.4, juce::sendNotificationSync);
    require(std::abs(EditorTestAccess::linkedYangPosition(editor) - 0.4f) < 1.0e-3f,
            "linked YANG knob did not follow yin immediately");
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(balanceBar),
            "changing linked yin did not invalidate the balance gauge");

    editor.setCachedComponentImage(nullptr);
}

// The BYPASSED text is painted by the editor, not by the button.
void testHostBypassChangesInvalidateTheBalance() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    const auto balance = EditorTestAccess::balanceValue(editor);

    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());
    for (const auto* id : { "punish", "analogFinish", "autoGain", "bypass" }) {
        auto* button = dynamic_cast<juce::Button*>(findByIdRecursive(editor, id));
        require(button != nullptr, "a toggle is missing");
        for (const auto value : { 1.0f, 0.0f }) {
            raw->reset();
            processor.parameters.getParameter(id)->setValueNotifyingHost(value);
            require(button->getToggleState() == (value > 0.5f), "a host change did not reach the toggle");
            require(raw->covers(balance) == (juce::String(id) == "bypass"),
                    "only BYPASS may invalidate the balance gauge, and it must");
        }
        raw->reset();
        button->setState(juce::Button::buttonOver);
        require(!raw->covers(balance), "hovering a toggle repaints the editor");
    }
    editor.setCachedComponentImage(nullptr);
}

void testLinkedYangIsDimmed() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yin != nullptr && yang != nullptr, "macro sliders are missing");
    yin->setValue(0.6, juce::sendNotificationSync);
    yang->setValue(0.6, juce::sendNotificationSync);
    const auto capAlpha = [&] {
        const auto image = yang->createComponentSnapshot(yang->getLocalBounds(), true, 1.0f);
        const auto dialCentre = (yang->getHeight() - yang->getTextBoxHeight()) / 2;
        // Left of the rivet, clear of the pointer at 60 %.
        return image.getPixelAt(yang->getWidth() / 2 - yang->getWidth() / 6, dialCentre).getFloatAlpha();
    };
    require(capAlpha() > 0.95f, "the enabled YANG cap is not opaque");
    processor.parameters.getParameter("link")->setValueNotifyingHost(1.0f);
    EditorTestAccess::tick(editor);
    require(std::abs(capAlpha() - 0.55f) < 0.03f, "the linked YANG knob is not dimmed");

    // The linked knob must follow YIN at once, not on the next refresh tick.
    yin->setValue(0.3, juce::sendNotificationSync);
    require(std::abs(EditorTestAccess::linkedYangPosition(editor) - 0.3f) < 1.0e-3f, "the linked YANG knob trails YIN");
}

// Regression (review 2026-10-23): the 30 Hz refresh used to see the cleared
// factory index after a user-preset recall and snap the browser back to the
// stale factory entry, and the same factory entry could then not be re-applied.
void testUserPresetSelectionSurvivesRefreshAndFactoryReapplies() {
    YinYengAudioProcessor processor;
    const auto factoryYin = yinyeng::presets::all()[static_cast<std::size_t>(processor.getCurrentProgram())].yin;
    require(std::abs(factoryYin - 0.9f) > 0.05f, "setup: factory yin must differ from the user value");
    auto& yinParameter = *processor.parameters.getParameter("yin");
    yinParameter.setValueNotifyingHost(yinParameter.convertTo0to1(0.9f));
    processor.saveUserPreset("Mine");

    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");

    constexpr int firstUserId = 1000;
    browser->setSelectedId(firstUserId, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == firstUserId,
            "the refresh timer replaced the loaded user preset with a stale factory entry");

    // Re-selecting the factory preset that was current before the user recall
    // must apply it again, not be swallowed as "already selected".
    const auto factoryId = processor.getCurrentProgram() + 1;
    yinParameter.setValueNotifyingHost(yinParameter.convertTo0to1(0.9f));
    browser->setSelectedId(factoryId, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == factoryId, "factory preset selection did not stick");
    require(std::abs(processor.parameters.getRawParameterValue("yin")->load() - factoryYin) < 1.0e-3f,
            "re-selecting the previous factory preset after a user recall did not re-apply it");
}

// A host program change while a user preset owns the browser must release the
// sentinel; otherwise the browser stays on the user entry indefinitely.
void testHostProgramChangeReleasesUserPresetSentinel() {
    YinYengAudioProcessor processor;
    auto& yinParameter = *processor.parameters.getParameter("yin");
    yinParameter.setValueNotifyingHost(yinParameter.convertTo0to1(0.9f));
    processor.saveUserPreset("Mine");
    processor.setCurrentProgram(processor.getCurrentProgram());
    juce::MemoryBlock factoryState;
    processor.getStateInformation(factoryState);

    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(browser != nullptr, "presetBrowser is missing");
    browser->setSelectedId(1000, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 1000, "setup: user preset was not selected");

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 1000, "same-program state restore lost the user selection");

    const auto hostProgram = processor.getCurrentProgram();
    processor.setStateInformation(factoryState.getData(), static_cast<int>(factoryState.getSize()));
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == hostProgram + 1, "same-index factory state did not reclaim the browser");
    browser->setSelectedId(1000, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 1000, "user preset could not be selected after factory state recall");
    for (const auto program : { hostProgram, (hostProgram + 1) % processor.getNumPrograms() }) {
        processor.setCurrentProgram(program);
        EditorTestAccess::tick(editor);
        require(browser->getSelectedId() == program + 1,
                "host program change left the browser stuck on the user preset");
        browser->setSelectedId(1000, juce::sendNotificationSync);
        EditorTestAccess::tick(editor);
        require(browser->getSelectedId() == 1000, "user preset could not be selected again");
    }
}

void testMacroPercentOnlyShowsWhileMoving() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yin != nullptr && yang != nullptr, "a control is missing");

    // The value box is a child of the slider.
    const auto textBox = [](juce::Slider& slider) -> juce::Label& {
        for (auto* child : slider.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child))
                return *label;
        require(false, "a macro has no text box");
        std::abort();
    };
    const auto alpha = [&](juce::Slider& slider) { return textBox(slider).getAlpha(); };
    const auto ticks = [&](int count) {
        for (int tick = 0; tick < count; ++tick)
            EditorTestAccess::tick(editor);
    };
    const auto hold = EditorTestAccess::readoutHoldTicks;
    const juce::Point<float> onKnob { 150.0f, 130.0f };
    const auto mouseAt = [&](juce::ModifierKeys modifiers) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), onKnob, modifiers,
                                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, yin, yin, now, onKnob, now, 1, false);
    };
    const auto press = [&] { yin->mouseDown(mouseAt(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier))); };
    const auto release = [&] { yin->mouseUp(mouseAt(juce::ModifierKeys())); };

    require(alpha(*yin) == 0.0f && alpha(*yang) == 0.0f, "the macro percentage is visible at rest");
    const auto boxCentre = textBox(*yin).getBounds().getCentre();
    require(yin->getComponentAt(boxCentre) == yin, "the hidden percentage box takes clicks at rest");

    press();
    require(alpha(*yin) == 1.0f, "dragging did not show the percentage");
    require(alpha(*yang) == 0.0f, "dragging one macro showed the other's percentage");
    ticks(hold * 5);
    require(alpha(*yin) == 1.0f, "the percentage faded while the button was still down");
    release();
    require(yin->getComponentAt(boxCentre) != yin, "the visible percentage box does not take clicks");
    ticks(hold);
    require(alpha(*yin) == 0.0f, "the percentage did not fade out after the movement");
    require(yin->getComponentAt(boxCentre) == yin, "the faded percentage box still takes clicks");

    textBox(*yin).showEditor();
    require(alpha(*yin) == 1.0f, "opening the text editor did not show the box");
    ticks(hold * 5);
    require(alpha(*yin) == 1.0f, "the box faded while its text was being edited");
    textBox(*yin).hideEditor(true);
    ticks(hold);
    require(alpha(*yin) == 0.0f, "the box did not fade after the text editor closed");

    EditorTestAccess::pressKeyOnYang(editor, juce::KeyPress(juce::KeyPress::pageUpKey));
    require(alpha(*yang) == 0.0f, "a key that moves nothing showed the percentage");
    EditorTestAccess::pressKeyOnYang(editor, juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0));
    require(alpha(*yang) == 0.0f, "a modified arrow key showed the percentage");
    EditorTestAccess::pressKeyOnYang(editor, juce::KeyPress(juce::KeyPress::upKey));
    require(alpha(*yang) == 1.0f, "an arrow key did not show the percentage");
    ticks(hold);

    auto* link = processor.parameters.getParameter("link");
    require(link != nullptr, "the link parameter is missing");
    link->setValueNotifyingHost(1.0f);
    EditorTestAccess::tick(editor);
    yang->onDragStart();
    require(alpha(*yang) == 0.0f, "a disabled YANG showed the percentage");
    link->setValueNotifyingHost(0.0f);
    EditorTestAccess::tick(editor);
}
}

int main() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    testEditorExposesEveryRequiredControlAtAllSizes();
    testAutoGainKeepsItsCaptionAtAllSizes();
    testToggleCaptionsFitTheirPills();
    testTabVisitsEveryControlAndValueBoxInOrder();
    testMacrosStayEqualAndBalancedAcrossSizes();
    testNoVisibleControlsOverlap();
    testCaptionsAndLinkStayClearAtEverySize();
    testHeaderControlsShareOneRow();
    testBalanceGaugeIsClearAndCentred();
    testStripSharesOnePanel();
    testBalanceTextFollowsTheAudibleMacros();
    testMeterHoldsTheClipIndication();
    testMeterStopsRepaintingInSilence();
    testDarkThemeIsReadable();
    testControlsAreAccessibleAndBoundToParameters();
    testLegacyControlsAreGone();
    testPresetBrowserListsTheFactoryBank();
    testFreshEditorShowsNoPresetUntilOneIsApplied();
    testUserPresetListFollowsStateChangesWhileOpen();
    testSavingAUserPresetSelectsIt();
    testReadoutsUseTheDefaultPalette();
    testMacroChangesInvalidateTheBalance();
    testHostBypassChangesInvalidateTheBalance();
    testLinkedYangIsDimmed();
    testUserPresetSelectionSurvivesRefreshAndFactoryReapplies();
    testHostProgramChangeReleasesUserPresetSentinel();
    testMacroPercentOnlyShowsWhileMoving();
    testLevelReadoutsFollowThePeaks();
    testLinkDrivesTheYangKnob();
    std::cout << "PASS: editor contract\n";
    return EXIT_SUCCESS;
}
