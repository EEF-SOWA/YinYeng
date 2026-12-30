#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "../Source/UI/EditorDrawing.h"
#include "../Source/UI/HarmonicPreview.h"
#include "support/Require.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <cstddef>
#include <vector>

struct EditorTestAccess {
    static void tick(YinYengAudioProcessorEditor& editor) { editor.timerCallback(); }
    static bool saveAs(YinYengAudioProcessorEditor& editor, const juce::String& name) {
        return editor.presetBrowserController.saveAs(name);
    }
    static void refreshPresetList(YinYengAudioProcessorEditor& editor) { editor.presetBrowser.onPopupOpening(); }
    static void clickAnalogFinish(YinYengAudioProcessorEditor& editor) {
        editor.analogFinish.internalClickCallback(juce::ModifierKeys{});
    }
    static void changeQuality(YinYengAudioProcessorEditor& editor, int itemId) {
        editor.quality.setSelectedId(itemId, juce::sendNotificationSync);
    }
    static void dragStarted(juce::Slider& slider) { slider.onDragStart(); }
    static void dragEnded(juce::Slider& slider) { slider.onDragEnd(); }
    static juce::String clipboardText(YinYengAudioProcessorEditor& editor, bool macro) {
        return macro ? editor.yinMacro.clipboardText() : editor.inputTrim.clipboardText();
    }
    static void stepPreset(YinYengAudioProcessorEditor& editor, int delta) {
        editor.presetBrowserController.stepPreset(delta);
    }
    static void deleteActiveUserPreset(YinYengAudioProcessorEditor& editor) {
        editor.presetBrowserController.deleteActiveUserPreset();
    }
    static bool isPresetModified(const YinYengAudioProcessorEditor& editor) {
        return editor.presetBrowserController.isModified();
    }
    static const auto& captions(const YinYengAudioProcessorEditor& editor) { return editor.layout.captions; }
    static juce::Rectangle<int> stageArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.stageArea; }
    static float linkedYangPosition(const YinYengAudioProcessorEditor& editor) { return editor.lookAndFeel.getLinkedYangPosition(); }
    static juce::Rectangle<int> headerArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.headerArea; }
    static juce::Rectangle<int> stripArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.stripArea; }
    static juce::Rectangle<int> balanceEmblem(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceEmblem; }
    static juce::Rectangle<int> balanceValue(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceValueArea; }
    static juce::Rectangle<int> previewWell(const YinYengAudioProcessorEditor& editor) { return editor.layout.previewWell; }
    static juce::Rectangle<int> balanceRow(const YinYengAudioProcessorEditor& editor) { return editor.layout.balanceRow; }
    static juce::Rectangle<int> previewDivider(const YinYengAudioProcessorEditor& editor) { return editor.layout.previewDivider; }
    static juce::Rectangle<int> meterScale(const YinYengAudioProcessorEditor& editor) { return editor.layout.meterScale; }
    static const auto& previewSnapshot(const YinYengAudioProcessorEditor& editor) { return editor.previewSnapshot; }
    static juce::String balanceText(const YinYengAudioProcessorEditor& editor) { return editor.balanceText(); }
    static juce::Rectangle<int> wordmarkArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.wordmarkArea; }
    static juce::Rectangle<int> sealArea(const YinYengAudioProcessorEditor& editor) { return editor.layout.sealArea; }
    static juce::Rectangle<int> centreColumn(const YinYengAudioProcessorEditor& editor) { return editor.layout.centreColumn; }
    static juce::Rectangle<int> yinTitle(const YinYengAudioProcessorEditor& editor) { return editor.layout.yinTitleArea; }
    static juce::Rectangle<int> yangTitle(const YinYengAudioProcessorEditor& editor) { return editor.layout.yangTitleArea; }
    static juce::Rectangle<int> outputCaption(const YinYengAudioProcessorEditor& editor) { return editor.layout.outputCaptionArea; }
    static juce::Rectangle<int> yinFoot(const YinYengAudioProcessorEditor& editor) { return editor.layout.yinFootArea; }
    static int stripDividerX(const YinYengAudioProcessorEditor& editor) { return editor.layout.stripDividerX; }
    static int matchDividerX(const YinYengAudioProcessorEditor& editor) { return editor.layout.matchDividerX; }
};

namespace {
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
        "analogFinish", "bypass", "link", "punish", "presetPrev", "presetBrowser", "presetNext",
        "savePreset", "undoButton", "redoButton", "abToggle", "abCopy",
        "inputMeter", "outputMeter", "compensationReadout",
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

void testResponsiveReadouts() {
    using namespace yinyeng::ui::tokens;
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    const auto& lf = dynamic_cast<const YinYengLookAndFeel&>(editor.getLookAndFeel());
    const auto check = [&](int width, int height, const Metrics& expected) {
        editor.setSize(width, height);
        require(&lf.getMetrics() == &expected, "incorrect font tier after resize");
        const auto checkLabel = [&](const char* id, float size, const juce::String& text) {
            auto* component = findByIdRecursive(editor, id);
            require(component != nullptr, "missing readout control");
            auto* label = dynamic_cast<juce::Label*>(component);
            for (auto* child : component->getChildren())
                if (auto* box = dynamic_cast<juce::Label*>(child))
                    label = box;
            require(label && juce::approximatelyEqual(label->getFont().getHeight(), size), "stale readout font");
            if (dynamic_cast<juce::Slider*>(component))
                require(label->findColour(juce::Label::outlineColourId).isTransparent(), "default slider outline leaked");
            const auto area = label->getBorderSize().subtractedFrom(label->getLocalBounds());
            require(juce::GlyphArrangement::getStringWidth(label->getFont(), text) <= area.getWidth()
                        && size <= area.getHeight(), "readout needs compression");
        };
        checkLabel("yinMacro", expected.value, "100 %");
        checkLabel("yangMacro", expected.value, "100 %");
        checkLabel("input", expected.trim, "-24.0 dB");
        checkLabel("output", expected.trim, "+24.0 dB");
        checkLabel("mix", expected.trim, "100 %");
        checkLabel("quality", expected.body, "NORMAL");
        checkLabel("presetBrowser", expected.body, "SELECT PRESET");
        checkLabel("compensationReadout", expected.match, "+24.0 dB");
        checkLabel("outputReadout", expected.caption, "OUT -60.0 dB");
        checkLabel("inputReadout", expected.caption, "IN -60.0 dB");
        checkLabel("deltaReadout", expected.caption, juce::String::fromUTF8("\xce\x94 +72.0 dB"));
        for (const auto& caption : EditorTestAccess::captions(editor)) {
            const auto text = caption.text == "OUTPUT" ? juce::String::fromUTF8("OUT \xc2\xb7 TAPE") : caption.text;
            require(juce::GlyphArrangement::getStringWidth(lf.captionFont(caption.size, true), text) <= caption.area.getWidth(),
                    "caption needs compression");
        }
    };
    check(820, 560, small);
    check(939, 620, small);
    check(940, 619, small);
    check(940, 620, medium);
    check(1079, 700, medium);
    check(1080, 699, medium);
    check(1080, 700, large);
    check(1180, 760, large);
    check(1180, 560, small);
    check(820, 760, small);
    check(980, 640, medium);
    check(820, 560, small);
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
            require(juce::GlyphArrangement::getStringWidth(lookAndFeel->captionFont(lookAndFeel->getMetrics().button, true), toggle->getButtonText())
                        <= static_cast<float>(YinYengLookAndFeel::toggleTextArea(*toggle).toNearestInt().getWidth()),
                    "a toggle caption is squeezed inside its pill");
        }
    }
}

// Every knob is followed by its own value box, so a value can be typed without the mouse.
void testTabVisitsEveryControlAndValueBoxInOrder() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    // Enable both undo and redo so Tab traverses every header control in order.
    processor.setCurrentProgram(1);
    processor.setCurrentProgram(2);
    processor.performUndo();
    EditorTestAccess::tick(editor);
    const std::vector<juce::String> expected { "yinMacro", "yinMacro value", "yangMacro", "yangMacro value", "link",
                                               "input", "input value", "mix", "mix value", "output", "output value",
                                               "punish", "analogFinish", "autoGain", "quality",
                                               "presetPrev", "presetBrowser", "presetNext", "savePreset",
                                               "undoButton", "redoButton", "abToggle", "abCopy", "bypass" };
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
        const auto yinTitle = EditorTestAccess::yinTitle(editor);
        const auto yangTitle = EditorTestAccess::yangTitle(editor);
        require(!yinTitle.isEmpty() && !yangTitle.isEmpty(), "the macro titles collapsed");
        require(yinTitle.getBottom() <= yinBounds.getY() && yangTitle.getBottom() <= yangBounds.getY(),
                "a macro title overlaps its dial");
        require(!yinTitle.intersects(yangTitle) && !yinTitle.intersects(yinBounds) && !yangTitle.intersects(yangBounds),
                "a macro title overlaps another control");
        const auto yinFoot = EditorTestAccess::yinFoot(editor);
        require(yinFoot.getY() >= yinBounds.getBottom(), "the macro foot caption overlaps the value box");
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
        const auto valueArea = EditorTestAccess::balanceValue(editor);
        const auto linkArea = link->getBounds();
        require(!linkArea.intersects(valueArea) && valueArea.getX() + valueArea.getWidth() <= linkArea.getX(),
                "the LINK control covers the balance readout");
        require(linkArea.getX() - EditorTestAccess::balanceEmblem(editor).getRight() > 0,
                "the LINK control covers the balance emblem");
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
        require(header.contains(EditorTestAccess::sealArea(editor)), "the vermilion seal left the header");
        require(EditorTestAccess::sealArea(editor).getRight() <= reference->getX(), "the seal collides with QUALITY");
        auto previousRight = wordmark.getRight();
        for (const auto* id : { "quality", "presetPrev", "presetBrowser", "presetNext", "savePreset",
                                "undoButton", "redoButton", "abToggle", "abCopy", "bypass" }) {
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
        const auto preview = EditorTestAccess::previewWell(editor);
        const auto row = EditorTestAccess::balanceRow(editor);
        const auto emblem = EditorTestAccess::balanceEmblem(editor);
        const auto value = EditorTestAccess::balanceValue(editor);
        const auto divider = EditorTestAccess::previewDivider(editor);
        const auto scale = EditorTestAccess::meterScale(editor);
        auto* link = findByIdRecursive(editor, "link");
        auto* inMeter = findByIdRecursive(editor, "inputMeter");
        auto* outMeter = findByIdRecursive(editor, "outputMeter");
        require(link != nullptr && inMeter != nullptr && outMeter != nullptr, "a centre-column control is missing");
        const auto linkBounds = link->getBounds();
        const auto inBounds = inMeter->getBounds();
        const auto outBounds = outMeter->getBounds();

        // Upper tier: harmonic preview well with the balance row directly below it.
        require(column.contains(preview) && preview.getHeight() >= 112, "the harmonic preview well collapsed");
        require(preview.getBottom() <= row.getY() && row.getBottom() <= divider.getY(),
                "the centre column is not stacked preview, balance row, divider");
        require(row.getHeight() == linkBounds.getHeight() && row.getHeight() == findByIdRecursive(editor, "quality")->getHeight(),
                "the balance row left the shared control height");
        require(emblem.getWidth() >= 28 && emblem.getWidth() == emblem.getHeight(), "the balance emblem collapsed");
        const int colX = column.getX(), colR = colX + column.getWidth();
        const int valueLeft = value.getX(), valueWidth = value.getWidth();
        require(valueLeft >= colX && value.getY() >= column.getY() && value.getY() < column.getY() + column.getHeight(),
                "the balance row left the centre column");
        const int emblemL = emblem.getX(), emblemW = emblem.getWidth();
        require(emblemL >= colX && emblemL + emblemW <= colR && emblem.getY() >= column.getY(),
                "the balance emblem left the centre column");
        const int linkL = linkBounds.getX(), linkW = linkBounds.getWidth();
        require(linkL >= colX && linkL + linkW <= colR && linkBounds.getY() >= column.getY(),
                "LINK left the centre column");
        require(valueLeft >= emblemL + emblemW, "the balance text overlaps the balance emblem");
        require(value.getWidth() >= 130, "the balance text is squeezed below 130 px at the minimum width");

        // Lower tier: adjacent IN/OUT meters around one shared scale column.
        require(divider.getBottom() <= inBounds.getY(), "the level bridge did not start below the divider");
        require(inBounds.getRight() == scale.getX() && scale.getRight() == outBounds.getX(),
                "the shared dB scale does not sit between the two meters");
        require(outBounds.getX() - inBounds.getRight() <= 72, "the meters are no longer an adjacent bridge");
        require(inBounds.getHeight() >= 80 && inBounds.getHeight() == outBounds.getHeight(),
                "the meters are too short or unequal");
        require(column.contains(inBounds) && column.contains(scale) && column.contains(outBounds),
                "the level bridge left the centre column");
        const auto previewWell = EditorTestAccess::previewWell(editor);
        require(inBounds.getY() >= previewWell.getBottom() && outBounds.getY() >= previewWell.getBottom(),
                "the meters sit on the preview tier");

        std::vector<juce::Component*> leaves;
        collectVisibleLeaves(editor, leaves);
        for (auto* leaf : leaves) {
            const auto bounds = editor.getLocalArea(leaf->getParentComponent(), leaf->getBounds());
            const bool centreControl = bounds.getX() >= column.getX() && bounds.getRight() <= column.getRight();
            if (!centreControl)
                continue;
            // LINK sits inside the balance row; the value area ends one gap before it, one gap after the emblem.
            if (leaf->getComponentID() == "link")
                continue;
            require(!bounds.intersects(emblem) && !bounds.intersects(value) && !bounds.intersects(preview)
                        && !bounds.intersects(divider),
                    "a centre-column control overlaps a painted centre-column layer");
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
        const auto trimDivider = EditorTestAccess::stripDividerX(editor);
        const auto matchDivider = EditorTestAccess::matchDividerX(editor);
        auto* autoGain = findByIdRecursive(editor, "autoGain");
        auto* match = findByIdRecursive(editor, "compensationReadout");
        require(autoGain != nullptr && match != nullptr, "AUTO GAIN or MATCH is missing");
        const auto autoGainBounds = autoGain->getBounds();
        const auto matchBounds = match->getBounds();

        // Group 1: TRIM on the left of the first divider.
        for (const auto* id : { "input", "mix", "output" }) {
            auto* control = findByIdRecursive(editor, id);
            require(control != nullptr, "a trim is missing");
            const auto bounds = control->getBounds();
            require(strip.contains(bounds) && bounds.getRight() < trimDivider, "a trim left the TRIM group");
            require(bounds.getHeight() >= 44, "a trim dial area is below 44 px");
        }

        // Group 2: CHARACTER toggles centred between the two dividers, clamped narrow.
        auto* reference = findByIdRecursive(editor, "punish");
        require(reference != nullptr, "PUNISH is missing");
        auto previousRight = 0;
        for (const auto* id : { "punish", "analogFinish" }) {
            auto* control = findByIdRecursive(editor, id);
            require(control != nullptr, "a character toggle is missing");
            const auto bounds = control->getBounds();
            require(strip.contains(bounds), "a character toggle left the strip");
            require(bounds.getWidth() == reference->getWidth() && bounds.getWidth() <= 124,
                    "a character toggle is stretched or differs in size");
            require(bounds.getHeight() >= 32, "a character toggle is below the 32 px hit target");
            require(bounds.getY() == autoGainBounds.getY(), "the strip toggles are not on one row");
            require(bounds.getX() > trimDivider && bounds.getRight() < matchDivider,
                    "a character toggle left the CHARACTER group");
            if (previousRight != 0)
                require(bounds.getX() > previousRight, "the character toggles are out of order");
            previousRight = bounds.getRight();
        }

        // Group 3: AUTO GAIN immediately left of the recessed MATCH well, right of the second divider.
        require(strip.contains(autoGainBounds) && strip.contains(matchBounds), "the LEVEL MATCH pair left the strip");
        require(matchDivider < autoGainBounds.getX() && autoGainBounds.getRight() < matchBounds.getX(),
                "AUTO GAIN is not immediately left of MATCH in its own group");
        require(matchBounds.getX() - autoGainBounds.getRight() <= 8, "AUTO GAIN is detached from MATCH");
        require(autoGainBounds.getHeight() >= 32 && matchBounds.getHeight() >= 32, "a LEVEL MATCH control is too short");
        require(autoGainBounds.getY() == matchBounds.getY(), "AUTO GAIN and MATCH are not on one row");
        require(matchBounds.getWidth() >= 92 && matchBounds.getWidth() <= 108, "the MATCH well is not clamped");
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
    require(contrast(palette.textMuted, palette.panelTop) >= 4.5f, "the strip top captions are unreadable");
    require(contrast(palette.textMuted, palette.surfaceWell) >= 4.5f, "the preview labels are unreadable on the well");
    require(contrast(palette.yin, palette.background) >= 4.5f, "the YIN accent is unreadable");
    require(contrast(palette.yin, palette.panel) >= 4.5f, "the YIN accent is unreadable on the strip");
    require(contrast(palette.yang, palette.background) >= 4.5f, "the YANG accent is unreadable");
    require(contrast(palette.yang, palette.panel) >= 4.5f, "the YANG accent is unreadable on the strip");
    require(contrast(palette.alert, palette.background) >= 4.5f, "the ALERT accent is unreadable");
    require(contrast(palette.alert, palette.panel) >= 4.5f, "the ALERT accent is unreadable on the strip");
    require(contrast(palette.meterFill, palette.surfaceWell) >= 4.5f, "the meter fill is unreadable on the well");
    require(contrast(palette.porcelainPointer, palette.porcelainCapTop) >= 4.5f, "the YANG pointer is unreadable on porcelain");
    require(contrast(palette.porcelainPointer, palette.porcelainCapBottom) >= 4.5f, "the YANG pointer is unreadable on porcelain");
    require(contrast(palette.yin, palette.sumiCapTop) >= 4.5f, "the YIN pointer is unreadable on sumi");
    require(contrast(palette.yin, palette.sumiCapBottom) >= 4.5f, "the YIN pointer is unreadable on sumi");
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
    const auto yangBox = [&]() -> juce::Label& {
        for (auto* child : yang->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child))
                return *label;
        require(false, "yangMacro has no value box");
        std::abort();
    };
    require(yangBox().getText() == yin->getTextFromValue(yin->getValue()),
            "the linked YANG value box does not show the value driving the dial");
    yin->setValue(0.55, juce::sendNotificationSync);
    require(yangBox().getText() == "55 %", "the linked YANG value box did not follow a YIN drag");
    require(std::abs(processor.parameters.getRawParameterValue("yang")->load() - 0.2f) < 1.0e-3f,
            "moving linked YIN overwrote the stored YANG value");

    // A preset or host turns LINK off with no click on the button.
    processor.parameters.getParameter("link")->setValueNotifyingHost(0.0f);
    EditorTestAccess::tick(editor);
    require(yang->isEnabled(), "unlinking from the host left the YANG knob disabled");
    require(EditorTestAccess::linkedYangPosition(editor) < 0.0f, "the unlinked YANG knob kept drawing YIN");
    require(yangBox().getText() == yang->getTextFromValue(yang->getValue()),
            "unlinking did not restore the stored YANG value box");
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
    // IN and OUT share one neutral meter tone, never the YIN/YANG accents.
    const auto inColour = readoutColour("inputReadout");
    const auto outColour = readoutColour("outputReadout");
    require(inColour == palette.meterFill && outColour == palette.meterFill, "the level readouts lost the neutral meter tone");
    require(inColour != palette.yin && inColour != palette.yang && outColour != palette.yin && outColour != palette.yang,
            "a level readout collides with the YIN/YANG accent");
    require(readoutColour("deltaReadout") == palette.textMuted, "delta readout colour drifts from the palette");

    // AUTO GAIN and MATCH are visibly coupled: the readout dims when the matcher is off.
    auto* autoGain = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "autoGain"));
    require(autoGain != nullptr, "AUTO GAIN is missing");
    require(!autoGain->getToggleState(), "setup: AUTO GAIN should default to off");
    require(readoutColour("compensationReadout") == palette.textMuted.withAlpha(0.72f),
            "the MATCH readout stays bright while AUTO GAIN is off");
    autoGain->setToggleState(true, juce::sendNotificationSync);
    require(readoutColour("compensationReadout") == palette.text, "the MATCH readout did not brighten when AUTO GAIN is on");
    autoGain->setToggleState(false, juce::sendNotificationSync);
    require(readoutColour("compensationReadout") == palette.textMuted.withAlpha(0.72f),
            "the MATCH readout does not dim when AUTO GAIN is turned off");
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
    const auto preview = EditorTestAccess::previewWell(editor);
    const auto divider = EditorTestAccess::previewDivider(editor);
    require(!balanceEmblem.isEmpty() && !balanceValue.isEmpty() && !preview.isEmpty() && !divider.isEmpty(),
            "the centre-column paint layers collapsed");

    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());

    raw->reset();
    yin->setValue(0.85, juce::sendNotificationSync);
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(preview) && raw->covers(divider),
            "changing yin did not invalidate the balance and preview");

    raw->reset();
    yang->setValue(0.35, juce::sendNotificationSync);
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(preview) && raw->covers(divider),
            "changing yang did not invalidate the balance and preview");

    EditorTestAccess::tick(editor);
    raw->reset();
    for (int i = 0; i < 60; ++i)
        EditorTestAccess::tick(editor);
    require(!raw->all && raw->areas.empty(), "idle timer repainted the editor");

    // While linked, YIN drives the YANG knob and the preview together.
    processor.parameters.getParameter("link")->setValueNotifyingHost(1.0f);
    EditorTestAccess::tick(editor);
    raw->reset();
    yin->setValue(0.4, juce::sendNotificationSync);
    require(std::abs(EditorTestAccess::linkedYangPosition(editor) - 0.4f) < 1.0e-3f,
            "linked YANG knob did not follow yin immediately");
    require(raw->covers(balanceEmblem) && raw->covers(balanceValue) && raw->covers(preview) && raw->covers(divider),
            "changing linked yin did not invalidate the balance and preview");

    editor.setCachedComponentImage(nullptr);
}

// The BYPASSED text is painted by the editor, not by the button.
void testHostBypassChangesInvalidateTheBalance() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    const auto balance = EditorTestAccess::balanceValue(editor);
    const auto preview = EditorTestAccess::previewWell(editor);

    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());
    for (const auto* id : { "punish", "analogFinish", "autoGain", "bypass" }) {
        auto* button = dynamic_cast<juce::Button*>(findByIdRecursive(editor, id));
        require(button != nullptr, "a toggle is missing");
        const auto previewAffected = juce::String(id) != "autoGain" && juce::String(id) != "link";
        for (const auto value : { 1.0f, 0.0f }) {
            raw->reset();
            processor.parameters.getParameter(id)->setValueNotifyingHost(value);
            require(button->getToggleState() == (value > 0.5f), "a host change did not reach the toggle");
            // The balance readout lives in balanceRepaintArea; only BYPASS changes its text.
            require(raw->covers(balance) || !previewAffected || juce::String(id) == "bypass" || raw->all,
                    "an unrelated toggle invalidated the centre column");
            if (juce::String(id) == "bypass")
                require(raw->covers(balance), "BYPASS must invalidate the balance readout");
            require(raw->covers(preview) == previewAffected,
                    "a host change to a preview parameter did not invalidate the preview well");
            // (b) BYPASS also repaints the dimmed macro titles.
            if (juce::String(id) == "bypass") {
                require(raw->covers(EditorTestAccess::yinTitle(editor)) && raw->covers(EditorTestAccess::yangTitle(editor)),
                        "BYPASS did not invalidate the macro titles");
            }
        }
        raw->reset();
        button->setState(juce::Button::buttonOver);
        require(!raw->covers(balance) && !raw->covers(preview), "hovering a toggle repaints the editor");
    }
    editor.setCachedComponentImage(nullptr);
}

// Regression (review 2026-12-29): the tape caption repaint used the whole trim bounds, missed
// automation-driven crossings, and seeded its state from false, so an editor opened above
// 0 dB never repainted its caption when the output was lowered.
void testOutputTapeCaptionInvalidatesOnCrossing() {
    const auto makeRecorder = [](YinYengAudioProcessorEditor& editor, std::unique_ptr<InvalidationRecorder>& recorder) {
        recorder = std::make_unique<InvalidationRecorder>();
        auto* raw = recorder.get();
        editor.setCachedComponentImage(recorder.release());
        return raw;
    };

    {
        YinYengAudioProcessor processor;
        processor.prepareToPlay(48000.0, 256);
        auto* output = processor.parameters.getParameter("output");
        require(output != nullptr, "the output parameter is missing");
        output->setValueNotifyingHost(output->convertTo0to1(6.0f));

        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(980, 640);
        editor.setVisible(true);
        editor.resized();
        const auto caption = EditorTestAccess::outputCaption(editor);
        require(!caption.isEmpty(), "the OUTPUT caption area collapsed");
        std::unique_ptr<InvalidationRecorder> recorder;
        auto* raw = makeRecorder(editor, recorder);

        for (int tick = 0; tick < 2; ++tick)
            EditorTestAccess::tick(editor);
        raw->reset();

        // Automation crossing down through the unified +0.05 dB threshold.
        raw->reset();
        output->setValueNotifyingHost(output->convertTo0to1(0.04f));
        require(raw->covers(caption), "output automation crossing 0 dB did not invalidate the OUTPUT caption");
        raw->reset();
        output->setValueNotifyingHost(output->convertTo0to1(3.0f));
        require(raw->covers(caption), "output automation rising above 0 dB did not invalidate the OUTPUT caption");

        // Opened above 0 dB, then lowered to exact 0 dB: the caption must still repaint.
        editor.setCachedComponentImage(nullptr);
    }
    // Fresh editor opened while the restored output is above +0.05 dB.
    {
        YinYengAudioProcessor restored;
        auto* output = restored.parameters.getParameter("output");
        output->setValueNotifyingHost(output->convertTo0to1(6.0f));
        YinYengAudioProcessorEditor editor(restored);
        editor.setSize(980, 640);
        editor.setVisible(true);
        editor.resized();
        const auto caption = EditorTestAccess::outputCaption(editor);
        std::unique_ptr<InvalidationRecorder> recorder;
        auto* raw = makeRecorder(editor, recorder);
        EditorTestAccess::tick(editor);
        raw->reset();
        output->setValueNotifyingHost(output->convertTo0to1(0.0f));
        require(raw->covers(caption), "an editor opened above 0 dB did not invalidate OUTPUT when lowered to 0 dB");
        raw->reset();
        EditorTestAccess::tick(editor);
        require(!raw->covers(caption), "the OUTPUT caption kept repainting after it settled at 0 dB");
        editor.setCachedComponentImage(nullptr);
    }
    // Fresh editor opened below the threshold, raised by host automation across the unified threshold.
    {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(980, 640);
        editor.setVisible(true);
        editor.resized();
        const auto caption = EditorTestAccess::outputCaption(editor);
        std::unique_ptr<InvalidationRecorder> recorder;
        auto* raw = makeRecorder(editor, recorder);
        EditorTestAccess::tick(editor);
        raw->reset();
        auto* output = processor.parameters.getParameter("output");
        output->setValueNotifyingHost(output->convertTo0to1(0.04f));
        require(!raw->covers(caption), "the tape cue lit below the unified +0.05 dB threshold");
        raw->reset();
        output->setValueNotifyingHost(output->convertTo0to1(0.06f));
        require(raw->covers(caption), "the tape cue did not light above the unified +0.05 dB threshold");
        editor.setCachedComponentImage(nullptr);
    }
}

void testBypassInvalidatesMacroTitles() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    editor.resized();
    const auto yinTitle = EditorTestAccess::yinTitle(editor);
    const auto yangTitle = EditorTestAccess::yangTitle(editor);
    require(!yinTitle.isEmpty() && !yangTitle.isEmpty(), "the macro title areas collapsed");
    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());
    for (const auto value : { 1.0f, 0.0f }) {
        raw->reset();
        processor.parameters.getParameter("bypass")->setValueNotifyingHost(value);
        require(raw->covers(yinTitle) && raw->covers(yangTitle),
                "BYPASS did not invalidate the dimmed macro titles");
    }
    editor.setCachedComponentImage(nullptr);
}

void testHarmonicPreviewSanitisesAndClosesTheCycle() {
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto inf = std::numeric_limits<double>::infinity();
    const auto finite = [](const HarmonicPreview::Snapshot& s) {
        for (const auto h : s.harmonics)
            if (!std::isfinite(h))
                return false;
        return true;
    };
    HarmonicPreview::Params base;
    base.mix = 1.0;
    base.yin = 0.5;
    const auto cleanShot = HarmonicPreview::compute(base);
    HarmonicPreview::Params poisoned = base;
    poisoned.yin = nan;
    poisoned.yang = -inf;
    poisoned.inputDb = nan;
    poisoned.outputDb = inf;
    poisoned.mix = nan;
    const auto poisonedShot = HarmonicPreview::compute(poisoned);
    require(finite(poisonedShot), "non-finite preview parameters produced a non-finite preview");
    require(poisonedShot.harmonics[0] == 0.0f && poisonedShot.harmonics[0] == cleanShot.harmonics[0],
            "sanitised inputs did not land on the YANG=0 preference");

    // High drive must not push the soft-ceilinged wet trace beyond the 0.78 plot amplitude.
    for (const auto inputDb : { -12.0, 0.0, 12.0, 24.0 }) {
        for (const auto outputDb : { -6.0, 0.0, 6.0, 16.0 }) {
            HarmonicPreview::Params drive = base;
            drive.yin = 1.0;
            drive.yang = 1.0;
            drive.inputDb = inputDb;
            drive.outputDb = outputDb;
            const auto shot = HarmonicPreview::compute(drive);
            float peak = 0.0f;
            for (const auto w : shot.wetWave)
                peak = std::max(peak, std::abs(w));
            require(peak * 0.78f < 1.0f, "the soft-ceilinged wet trace can clip against the plot");
            require(finite(shot), "a driven preview produced a non-finite harmonic");
        }
    }
}

void testMeterBedUsesTrackColour() {
    YinYengMeter meter(true);
    meter.setBounds(0, 0, 16, 200);
    meter.setVisible(true);
    const auto image = meter.createComponentSnapshot(meter.getLocalBounds(), true, 1.0f);
    const auto& palette = yinyeng::ui::defaultPalette();
    // A pixel in the lower bed, away from the level fill and reference line.
    const auto pixel = image.getPixelAt(8, 188);
    const auto track = palette.meterTrack;
    require(std::abs(pixel.getRed() - track.getRed()) <= 2 && std::abs(pixel.getGreen() - track.getGreen()) <= 2
                && std::abs(pixel.getBlue() - track.getBlue()) <= 2,
            "the recessed meter bed is not filled with palette.meterTrack");
}

void testHarmonicPreviewReflectsParametersAndInvalidates() {
    const auto maxOf = [](const HarmonicPreview::Snapshot& s, std::initializer_list<int> indices) {
        float peak = 0.0f;
        for (const auto i : indices)
            peak = std::max(peak, s.harmonics[static_cast<std::size_t>(i - 2)]);
        return peak;
    };
    HarmonicPreview::Params base;
    base.mix = 1.0;

    // YIN is strictly odd: H3/H5/H7 dominate H2/H4/H6.
    auto odd = base;
    odd.yin = 0.8;
    const auto oddShot = HarmonicPreview::compute(odd);
    require(maxOf(oddShot, { 3, 5, 7 }) > 2.0f * maxOf(oddShot, { 2, 4, 6 }), "YIN did not dominate odd harmonics");
    require(oddShot.harmonics[0] < 0.02f, "YIN leaked into H2");

    // YANG is strictly even and DC-centred: H2/H4/H6 dominate H3/H5/H7.
    auto even = base;
    even.yang = 0.8;
    const auto evenShot = HarmonicPreview::compute(even);
    require(maxOf(evenShot, { 2, 4, 6 }) > 2.0f * maxOf(evenShot, { 3, 5, 7 }), "YANG did not dominate even harmonics");
    require(evenShot.harmonics[1] < 1.0e-4f && evenShot.harmonics[3] < 1.0e-4f, "YANG leaked into an odd harmonic");

    // Bypass returns the dry wave untouched with no harmonics.
    auto bypassed = odd;
    bypassed.bypassed = true;
    const auto bypassShot = HarmonicPreview::compute(bypassed);
    require(bypassShot.wetWave == bypassShot.dryWave, "bypass does not return the dry wave");
    for (const auto h : bypassShot.harmonics)
        require(h == 0.0f, "bypass still reports harmonics");

    // PUNISH and the positive-output tape stage add harmonic magnitude.
    auto clean = base;
    clean.yin = 0.5;
    const auto cleanShot = HarmonicPreview::compute(clean);
    const auto total = [](const HarmonicPreview::Snapshot& s) {
        float sum = 0.0f;
        for (const auto h : s.harmonics)
            sum += h;
        return sum;
    };
    auto punished = clean;
    punished.punish = true;
    require(total(HarmonicPreview::compute(punished)) > total(cleanShot), "PUNISH did not raise the harmonics");

    auto louder = clean;
    louder.inputDb = 12.0;
    require(total(HarmonicPreview::compute(louder)) > total(cleanShot), "more input drive did not raise the harmonics");

    // The tape stage above 0 dB drives the residual into a saturator, which adds harmonics to a clean blend.
    auto tapeDry = base;
    tapeDry.outputDb = 12.0;
    tapeDry.mix = 0.0;
    const auto tapeDryShot = HarmonicPreview::compute(tapeDry);
    require(tapeDryShot.harmonics[1] > 0.15f, "the tape stage above 0 dB did not add harmonics");
    require(tapeDryShot.wetWave != tapeDryShot.dryWave, "the tape stage left the dry wave unchanged");

    // Analog finish damps H6 and H7.
    auto bright = base;
    bright.yin = 0.8;
    bright.yang = 0.8;
    bright.inputDb = 12.0;
    bright.punish = true;
    const auto brightShot = HarmonicPreview::compute(bright);
    require(brightShot.harmonics[4] > 0.15f && brightShot.harmonics[5] > 0.10f,
            "setup: the bright probe has no H6/H7 to damp");
    auto finished = bright;
    finished.analogFinish = true;
    const auto finishedShot = HarmonicPreview::compute(finished);
    require(finishedShot.harmonics[4] < brightShot.harmonics[4]
                && finishedShot.harmonics[5] < brightShot.harmonics[5],
            "analog finish did not damp the top harmonics");

    // Every harmonic parameter invalidates the painted preview well.
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    editor.resized();
    const auto preview = EditorTestAccess::previewWell(editor);
    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());
    const std::pair<const char*, double> moves[] { { "yin", 0.8 }, { "yang", 0.7 }, { "input", 6.0 },
                                                   { "mix", 0.5 }, { "output", 6.0 }, { "punish", 1.0 },
                                                   { "analogFinish", 1.0 }, { "link", 1.0 }, { "bypass", 1.0 } };
    for (const auto& [id, value] : moves) {
        auto* parameter = processor.parameters.getParameter(id);
        require(parameter != nullptr, "a preview parameter is missing");
        raw->reset();
        const auto normalisedValue = parameter->getParameterID() == "input" || parameter->getParameterID() == "output"
                                         ? parameter->convertTo0to1(static_cast<float>(value))
                                         : static_cast<float>(value);
        parameter->setValueNotifyingHost(normalisedValue);
        require(raw->covers(preview), "a parameter change did not invalidate the preview well");
    }
    // The preview is computed when the parameter moves, not only on the next timer tick.
    require(EditorTestAccess::previewSnapshot(editor).harmonics[0] == 0.0f,
            "the bypassed preview still reports harmonics between repaints");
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
        // Inside the porcelain cap, left of the centre and clear of the pointer at 60 %.
        return image.getPixelAt(yang->getWidth() / 2 - yang->getWidth() / 8, dialCentre).getFloatAlpha();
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

void testMacroPercentIsAlwaysVisibleAndEditable() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    auto* link = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "link"));
    auto* bypass = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "bypass"));
    require(yin != nullptr && yang != nullptr && link != nullptr && bypass != nullptr, "a control is missing");

    // The value box is a child of the slider.
    const auto textBox = [](juce::Slider& slider) -> juce::Label& {
        for (auto* child : slider.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child))
                return *label;
        require(false, "a macro has no text box");
        std::abort();
    };
    const auto ticks = [&](int count) {
        for (int tick = 0; tick < count; ++tick)
            EditorTestAccess::tick(editor);
    };

    // Both boxes are opaque and clickable at rest.
    require(std::abs(textBox(*yin).getAlpha() - 1.0f) < 1.0e-3f
                && std::abs(textBox(*yang).getAlpha() - 1.0f) < 1.0e-3f,
            "a macro percentage is not fully visible at rest");
    const auto boxCentre = textBox(*yin).getBounds().getCentre();
    require(yin->getComponentAt(boxCentre) == &textBox(*yin), "the macro percentage box does not take clicks at rest");
    require(!textBox(*yin).getBounds().isEmpty() && textBox(*yin).getBounds().getWidth() >= 96, "the percentage box collapsed");

    // Resting boxes never fade back out.
    ticks(60);
    require(std::abs(textBox(*yin).getAlpha() - 1.0f) < 1.0e-3f && std::abs(textBox(*yang).getAlpha() - 1.0f) < 1.0e-3f,
            "a resting macro percentage faded away");

    // Drag updates both the readout text and the editable value.
    yin->setValue(0.42, juce::sendNotificationSync);
    require(textBox(*yin).getText().contains("42"), "the visible box does not follow a drag or host update");
    editor.setSize(1080, 700);
    textBox(*yin).showEditor();
    auto* input = textBox(*yin).getCurrentTextEditor();
    require(input != nullptr, "macro editor did not open");
    input->setText("47", false);
    editor.setSize(820, 560);
    require(textBox(*yin).getCurrentTextEditor() == input && input->getText() == "47"
                && input->getFont() == textBox(*yin).getFont(), "resize lost the edit or kept the previous font");
    require(std::abs(textBox(*yin).getAlpha() - 1.0f) < 1.0e-3f, "the value box dimmed while editing");
    textBox(*yin).hideEditor(true);
    ticks(30);
    require(textBox(*yin).getAlpha() >= 1.0f - 1.0e-3f, "the value box faded after editing");
    require(std::abs(processor.parameters.getRawParameterValue("yin")->load() - 0.42f) < 1.0e-3f,
            "the edited percentage did not reach the parameter");

    // Host or preset updates are reflected in the boxes.
    yang->setValue(0.27, juce::sendNotificationSync);
    require(textBox(*yang).getText().contains("27"), "a preset or host update is not reflected in the percentage box");

    // Linked YANG dims but stays present; bypass dims both.
    link->setToggleState(true, juce::sendNotificationSync);
    ticks(1);
    editor.setSize(1180, 760);
    require(textBox(*yang).getText() == textBox(*yin).getText(), "resizing lost linked YANG text");
    require(textBox(*yang).getAlpha() < textBox(*yin).getAlpha(), "the linked YANG box does not dim");
    require(textBox(*yang).getAlpha() > 0.3f, "the linked YANG box disappeared");
    link->setToggleState(false, juce::sendNotificationSync);
    require(std::abs(textBox(*yin).getAlpha() - 1.0f) < 1.0e-3f, "unlinking did not restore YIN opacity");
    bypass->setToggleState(true, juce::sendNotificationSync);
    editor.setSize(820, 560);
    require(textBox(*yin).getAlpha() < 1.0f && textBox(*yang).getAlpha() < 1.0f,
            "bypass did not dim the percentage boxes immediately");
    require(textBox(*yin).getAlpha() > 0.3f && textBox(*yang).getAlpha() > 0.3f, "the bypassed boxes disappeared");
    bypass->setToggleState(false, juce::sendNotificationSync);
    require(std::abs(textBox(*yin).getAlpha() - 1.0f) < 1.0e-3f && std::abs(textBox(*yang).getAlpha() - 1.0f) < 1.0e-3f,
            "the value boxes did not return to full opacity immediately");
}

void testLinkInitialStateAndYangAutomationKeepYangTextSynced() {
    YinYengAudioProcessor processor;
    auto& yinParam = *processor.parameters.getParameter("yin");
    auto& yangParam = *processor.parameters.getParameter("yang");
    auto& linkParam = *processor.parameters.getParameter("link");
    yinParam.setValueNotifyingHost(yinParam.convertTo0to1(0.8f));
    yangParam.setValueNotifyingHost(yangParam.convertTo0to1(0.2f));
    linkParam.setValueNotifyingHost(1.0f);

    YinYengAudioProcessorEditor editor(processor);
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yang != nullptr, "yangMacro missing");
    juce::Label* yangBox = nullptr;
    for (auto* child : yang->getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            yangBox = label;
    require(yangBox != nullptr, "yangMacro text box missing");
    require(yangBox->getText() == "80 %", "linked YANG box showed stored value before first timer tick");

    // Host automation moving YANG while linked must not overwrite the linked readout.
    yangParam.setValueNotifyingHost(yangParam.convertTo0to1(0.35f));
    require(yangBox->getText() == "80 %", "host YANG automation overwrote linked readout");
}

void testSavingAfterFactoryPresetReclaimsOnSameProgramRestore() {
    YinYengAudioProcessor processor;
    processor.setCurrentProgram(2);
    juce::MemoryBlock factoryState;
    processor.getStateInformation(factoryState);

    {
        YinYengAudioProcessorEditor editor(processor);
        EditorTestAccess::saveAs(editor, "Mine");
        EditorTestAccess::tick(editor);
        auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
        require(browser != nullptr && browser->getText() == "Mine", "saved preset not selected");

        processor.setStateInformation(factoryState.getData(), static_cast<int>(factoryState.getSize()));
        EditorTestAccess::tick(editor);
        require(browser->getSelectedId() == 3, "same-program factory restore did not reclaim browser after saveAs");
    }

    // Reopening after saving a user preset must not display the old factory preset.
    processor.setCurrentProgram(2);
    processor.saveUserPreset("Mine");
    YinYengAudioProcessorEditor reopened(processor);
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(reopened, "presetBrowser"));
    require(browser != nullptr && browser->getSelectedId() == 0,
            "reopened editor showed stale factory preset after saveUserPreset");
}

void testSliderTextFormattingAndParsing() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* input = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "input"));
    require(yin != nullptr && input != nullptr, "sliders missing");
    require(yin->getTextFromValue(0.5) == "50 %", "percent formatting mismatch");
    require(std::abs(yin->getValueFromText("50 %") - 0.5) < 1.0e-6, "percent parsing failed");
    require(std::abs(yin->getValueFromText("150") - 1.0) < 1.0e-6, "percent upper clamp failed");
    require(std::abs(yin->getValueFromText("-20") - 0.0) < 1.0e-6, "percent lower clamp failed");
    require(input->getTextFromValue(-0.04) == "0.0 dB", "near-zero dB formatting showed -0.0");
    require(input->getTextFromValue(3.5) == "+3.5 dB", "positive dB formatting missing plus sign");
    require(std::abs(input->getValueFromText("-6.5 dB") - (-6.5)) < 1.0e-6, "dB parsing failed");
    require(std::abs(input->getValueFromText("+99") - 24.0) < 1.0e-6, "dB clamp failed");
    require(std::abs(input->getValueFromText("abc") - 0.0) < 1.0e-6, "garbage text did not parse to 0");
}

void testBottomStripCharacterTogglesAreCentredBetweenDividers() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 980, 640 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        auto* punish = findByIdRecursive(editor, "punish");
        auto* analog = findByIdRecursive(editor, "analogFinish");
        require(punish != nullptr && analog != nullptr, "character toggles missing");
        const auto leftGap = punish->getX() - EditorTestAccess::stripDividerX(editor);
        const auto rightGap = EditorTestAccess::matchDividerX(editor) - analog->getRight();
        require(std::abs(leftGap - rightGap) <= 1, "character toggles are not centred between strip dividers");
    }
}

void testHeaderButtonsMeetMinimumClickTarget() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 940, 620 }, { 980, 640 }, { 1080, 700 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        for (const auto* id : { "presetPrev", "presetNext", "savePreset", "undoButton", "redoButton", "abToggle", "abCopy", "bypass" }) {
            auto* button = findByIdRecursive(editor, id);
            require(button != nullptr, "header button missing");
            require(button->getWidth() >= 32 && button->getHeight() >= 32,
                    "a header button fell below the 32x32 click target minimum");
        }
    }
}

void testMeterScaleLabelsNeverCrowdAtAnySize() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 820, 760 }, { 980, 640 }, { 1180, 560 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        auto* inMeter = findByIdRecursive(editor, "inputMeter");
        const auto& lf = dynamic_cast<const YinYengLookAndFeel&>(editor.getLookAndFeel());
        require(inMeter != nullptr, "inputMeter missing");
        const auto boxes = yinyeng::ui::EditorDrawing::meterScaleLabelBoxes(
            inMeter->getBounds(), EditorTestAccess::meterScale(editor), lf.getMetrics().scale);
        bool sawZero = false;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            if (boxes[i].first == 0)
                sawZero = true;
            for (std::size_t j = i + 1; j < boxes.size(); ++j)
                require(!boxes[i].second.expanded(0, 2).intersects(boxes[j].second),
                        "meter scale labels crowd or overlap");
        }
        require(sawZero, "meter scale omitted 0 dBFS");
    }
}

void testPresetStepInitAndModifiedIndicator() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* bypass = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "bypass"));
    require(browser != nullptr && yin != nullptr && bypass != nullptr, "preset controls missing");

    EditorTestAccess::stepPreset(editor, 1);
    require(processor.isFactoryPresetApplied() && processor.getCurrentProgram() == 0,
            "stepPreset(+1) did not select first factory preset");
    require(!EditorTestAccess::isPresetModified(editor), "freshly loaded preset marked modified");

    yin->setValue(0.95, juce::sendNotificationSync);
    EditorTestAccess::tick(editor);
    require(EditorTestAccess::isPresetModified(editor)
                && static_cast<bool>(browser->getProperties().getWithDefault("presetModified", false)),
            "editing a parameter did not set the preset modified indicator");

    EditorTestAccess::stepPreset(editor, -1);
    require(processor.getCurrentProgram() == processor.getNumPrograms() - 1,
            "stepPreset(-1) did not wrap around to last factory preset");
    require(!EditorTestAccess::isPresetModified(editor), "stepping to another preset kept modified flag");

    // Default (Init) resets sound parameters while leaving host bypass alone.
    bypass->setToggleState(true, juce::sendNotificationSync);
    browser->setSelectedId(900, juce::sendNotificationSync);
    require(!processor.isFactoryPresetApplied() && browser->getSelectedId() == 0,
            "Default (Init) did not clear preset selection");
    require(std::abs(yin->getValue()) < 1.0e-4 && bypass->getToggleState(),
            "Default (Init) did not reset sound or cleared bypass");

    // Save, recall, delete active user preset.
    EditorTestAccess::saveAs(editor, "TempUser");
    require(browser->getText() == "TempUser" && !EditorTestAccess::isPresetModified(editor),
            "saveAs did not select clean user preset");
    EditorTestAccess::deleteActiveUserPreset(editor);
    require(!processor.listUserPresets().contains("TempUser") && browser->getSelectedId() == 0,
            "deleteActiveUserPreset did not remove and deselect the user preset");
}

void testUndoRedoAndABControlsAndIdleQuietness() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* undo = dynamic_cast<juce::TextButton*>(findByIdRecursive(editor, "undoButton"));
    auto* redo = dynamic_cast<juce::TextButton*>(findByIdRecursive(editor, "redoButton"));
    auto* ab = dynamic_cast<juce::TextButton*>(findByIdRecursive(editor, "abToggle"));
    auto* abCopy = dynamic_cast<juce::TextButton*>(findByIdRecursive(editor, "abCopy"));
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    require(undo != nullptr && redo != nullptr && ab != nullptr && abCopy != nullptr && yin != nullptr,
            "undo/redo or A/B header controls missing");
    require(!undo->isEnabled() && !redo->isEnabled(), "fresh editor enabled undo/redo");

    processor.setCurrentProgram(1);
    EditorTestAccess::tick(editor);
    require(undo->isEnabled(), "undoButton did not enable after preset recall");
    require(editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)),
            "Cmd+Z shortcut was not handled");
    require(redo->isEnabled() && std::abs(yin->getValue()) < 1.0e-4, "Cmd+Z did not undo");
    require(editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)),
            "Shift+Cmd+Z shortcut was not handled");
    require(yin->getValue() > 0.5, "Shift+Cmd+Z did not redo");

    require(ab->onClick != nullptr && abCopy->onClick != nullptr, "A/B controls have no click handlers");
    ab->onClick();
    require(ab->getToggleState() && processor.isSlotBActive(), "abToggle did not switch to slot B");
    require(abCopy->getTooltip().contains("slot B"), "abCopy tooltip did not follow slot B");
    abCopy->onClick();

    // 60 steady idle ticks must produce zero repaints on header controls.
    std::vector<InvalidationRecorder*> recorders;
    for (juce::Component* c : { static_cast<juce::Component*>(undo), static_cast<juce::Component*>(redo),
                                static_cast<juce::Component*>(ab), static_cast<juce::Component*>(abCopy) }) {
        auto rec = std::make_unique<InvalidationRecorder>();
        recorders.push_back(rec.get());
        c->setCachedComponentImage(rec.release());
    }
    // setCachedComponentImage() itself schedules a repaint; clear it before sampling idle ticks.
    for (auto* rec : recorders)
        rec->reset();
    for (int tick = 0; tick < 60; ++tick)
        EditorTestAccess::tick(editor);
    for (auto* rec : recorders)
        require(!rec->all && rec->areas.empty(), "header control repainted while idle");
    for (juce::Component* c : { static_cast<juce::Component*>(undo), static_cast<juce::Component*>(redo),
                                static_cast<juce::Component*>(ab), static_cast<juce::Component*>(abCopy) })
        c->setCachedComponentImage(nullptr);
}

void testEditorSizePersistsAcrossReopen() {
    YinYengAudioProcessor processor;
    {
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(1040, 680);
    }
    YinYengAudioProcessorEditor reopened(processor);
    require(reopened.getWidth() == 1040 && reopened.getHeight() == 680,
            "reopened editor did not restore saved window size");
}

void testAlertWindowAndTextEditorUseDarkTheme() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto& lf = dynamic_cast<YinYengLookAndFeel&>(editor.getLookAndFeel());
    const auto& palette = lf.getPalette();
    require(lf.findColour(juce::AlertWindow::backgroundColourId) == palette.panel, "AlertWindow bg mismatch");
    require(lf.findColour(juce::AlertWindow::textColourId) == palette.text, "AlertWindow text mismatch");
    require(lf.findColour(juce::TextEditor::backgroundColourId) == palette.surfaceWell, "TextEditor bg mismatch");
    require(lf.findColour(juce::TextEditor::textColourId) == palette.text, "TextEditor text mismatch");
    require(lf.getAlertWindowTitleFont().getTypefaceName() == lf.captionFont(16.0f, true).getTypefaceName(),
            "AlertWindow title font is not bundled Barlow");
}

void testMeterClickClearsClipAndHasTooltip() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* meter = dynamic_cast<YinYengMeter*>(findByIdRecursive(editor, "outputMeter"));
    require(meter != nullptr && meter->getTooltip().isNotEmpty(), "outputMeter tooltip missing");
    meter->setLevel(1.0f);
    require(meter->isClipping() && meter->getHold() > 0.5f, "meter did not register clip and peak hold");
    meter->setLevel(0.0f);
    meter->clearPeakAndClip();
    require(!meter->isClipping() && meter->getHold() < 0.85f, "clearPeakAndClip did not clear clip/hold");
}

void testAltClickResetsRotarySlider() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* mix = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "mix"));
    require(mix != nullptr, "mix slider missing");
    mix->setValue(0.25, juce::sendNotificationSync);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::MouseEvent altClick(source, mix->getLocalBounds().getCentre().toFloat(),
                                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, mix, mix,
                                    juce::Time::getCurrentTime(), mix->getLocalBounds().getCentre().toFloat(),
                                    juce::Time::getCurrentTime(), 1, false);
    mix->mouseDown(altClick);
    require(std::abs(mix->getValue() - 1.0) < 1.0e-4, "Alt-click did not reset mix to default 1.0");
}

void testUndoOfSingleParameterAndFactorySelection() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* analog = dynamic_cast<juce::ToggleButton*>(findByIdRecursive(editor, "analogFinish"));
    require(browser != nullptr && yin != nullptr && analog != nullptr, "undo controls missing");

    {
        const juce::Slider::ScopedDragNotification drag(*yin);
        yin->setValue(0.4, juce::sendNotificationSync);
    }
    EditorTestAccess::clickAnalogFinish(editor);
    require(analog->getToggleState(), "user click did not enable ANALOG");
    processor.performUndo();
    EditorTestAccess::tick(editor);
    require(!analog->getToggleState() && std::abs(yin->getValue() - 0.4) < 1.0e-4,
            "undoing ANALOG also changed YIN");
    processor.performUndo();
    EditorTestAccess::tick(editor);
    require(std::abs(yin->getValue()) < 1.0e-4, "second undo did not restore YIN");

    EditorTestAccess::changeQuality(editor, 1);
    require(static_cast<int>(processor.parameters.getRawParameterValue("quality")->load()) == 0,
            "setup: user quality selection did not reach the parameter");
    processor.performUndo();
    EditorTestAccess::tick(editor);
    require(static_cast<int>(processor.parameters.getRawParameterValue("quality")->load()) == 1
                && std::abs(yin->getValue()) < 1.0e-4,
            "undoing QUALITY changed YIN or failed to restore Normal");

    require(EditorTestAccess::saveAs(editor, "TemporaryUndo"), "setup: save failed unexpectedly");
    browser->setSelectedId(1, juce::sendNotificationSync);
    browser->setSelectedId(2, juce::sendNotificationSync);
    processor.performUndo();
    EditorTestAccess::tick(editor);
    require(processor.getCurrentProgram() == 0 && processor.isFactoryPresetApplied(),
            "undo did not restore Presence selection");
    require(browser->getSelectedId() == 1 && !EditorTestAccess::isPresetModified(editor),
            "undo left the factory selection or modified marker stale");
    require(std::abs(yin->getValue() - yinyeng::presets::all()[0].yin) < 1.0e-4,
            "undo restored the wrong factory sound");
    processor.performRedo();
    EditorTestAccess::tick(editor);
    require(processor.getCurrentProgram() == 1 && browser->getSelectedId() == 2
                && !EditorTestAccess::isPresetModified(editor),
            "redo did not restore Body without a modified marker");
}

void testUndoSurvivesPresetToUserRoundTrip() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(EditorTestAccess::saveAs(editor, "Original"), "setup: save failed unexpectedly");
    processor.setCurrentProgram(2);
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 3, "setup: factory selection failed");
    processor.performUndo();
    EditorTestAccess::tick(editor);
    require(browser->getSelectedId() == 1000 && browser->getText() == "Original",
            "undo did not restore the user preset selection");
    require(!processor.isFactoryPresetApplied() && processor.getSelectedUserPresetName() == "Original",
            "undo did not restore the user preset identity");
}

void testPresetPopupSeesPresetSavedByAnotherInstance() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-editor-refresh-" + juce::String(juce::Time::getHighResolutionTicks()));
    {
        YinYengAudioProcessor viewed;
        YinYengAudioProcessor other;
        viewed.setUserPresetDirectory(tempDir);
        other.setUserPresetDirectory(tempDir);
        YinYengAudioProcessorEditor editor(viewed);
        auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
        require(browser != nullptr, "preset browser missing");
        require(other.saveUserPreset("From Other"), "setup: another instance failed to save");
        require(browser->indexOfItemId(1000) < 0, "setup: preset was already in the list");
        EditorTestAccess::refreshPresetList(editor);
        require(browser->indexOfItemId(1000) >= 0 && browser->getItemText(browser->indexOfItemId(1000)) == "From Other",
                "opening the preset menu did not refresh the disk list");
    }
    tempDir.deleteRecursively();
}

void testClipboardRoundTripKeepsParameterPrecision() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* input = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "input"));
    require(yin != nullptr && input != nullptr, "clipboard sliders missing");
    yin->setValue(0.624, juce::sendNotificationSync);
    input->setValue(3.54, juce::sendNotificationSync);
    const auto yinText = EditorTestAccess::clipboardText(editor, true);
    const auto inputText = EditorTestAccess::clipboardText(editor, false);
    require(std::abs(yin->getValueFromText(yinText) - 0.624) < 1.0e-6,
            "copy/paste lost macro precision");
    require(std::abs(input->getValueFromText(inputText) - 3.54) < 1.0e-6,
            "copy/paste lost trim precision");
}

void testFailedSaveLeavesBrowserUnchanged() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-finish-" + juce::String(juce::Time::getHighResolutionTicks()));
    tempDir.createDirectory();
    const auto blockingFile = tempDir.getChildFile("not-a-directory");
    require(blockingFile.replaceWithText("blocked"), "setup: could not create blocking file");
    {
        YinYengAudioProcessor processor;
        processor.setUserPresetDirectory(blockingFile);
        YinYengAudioProcessorEditor editor(processor);
        auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
        require(browser != nullptr, "preset browser missing");
        require(!EditorTestAccess::saveAs(editor, "FailedSave"), "save succeeded into a file path");
        require(browser->getSelectedId() == 0 && !EditorTestAccess::isPresetModified(editor),
                "failed save changed browser selection or modified state");
        require(!processor.listUserPresets().contains("FailedSave"), "failed save entered the session list");
    }
    tempDir.deleteRecursively();
}

void testQualityKeyboardChangesAreUndoable() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* quality = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "quality"));
    require(quality != nullptr, "quality control missing");
    require(quality->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)),
            "RIGHT did not change QUALITY");
    quality->handleAsyncUpdate();
    require(static_cast<int>(processor.parameters.getRawParameterValue("quality")->load()) == 2,
            "keyboard change did not reach QUALITY");
    processor.performUndo();
    require(static_cast<int>(processor.parameters.getRawParameterValue("quality")->load()) == 1,
            "undo did not revert keyboard QUALITY change");
}

void testDeletedUserPresetClearsBrowserSelection() {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("yinyeng-deleted-preset-" + juce::String(juce::Time::getHighResolutionTicks()));
    {
        YinYengAudioProcessor owner;
        YinYengAudioProcessor viewer;
        owner.setUserPresetDirectory(tempDir);
        viewer.setUserPresetDirectory(tempDir);
        require(owner.saveUserPreset("Shared"), "setup: shared preset save failed");
        YinYengAudioProcessorEditor editor(viewer);
        auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
        require(browser != nullptr, "preset browser missing");
        EditorTestAccess::refreshPresetList(editor);
        browser->setSelectedId(1000, juce::sendNotificationSync);
        EditorTestAccess::tick(editor);
        require(viewer.getSelectedUserPresetName() == "Shared", "setup: shared preset was not selected");
        require(owner.deleteUserPreset("Shared"), "setup: shared preset delete failed");

        EditorTestAccess::refreshPresetList(editor);
        EditorTestAccess::tick(editor);
        require(viewer.getSelectedUserPresetName().isEmpty() && browser->getSelectedId() == 0,
                "deleting the selected preset elsewhere left a stale selection");
        for (int tick = 0; tick < 10; ++tick)
            EditorTestAccess::tick(editor);
        require(browser->getSelectedId() == 0 && !EditorTestAccess::isPresetModified(editor),
                "missing preset left the browser unstable");
    }
    tempDir.deleteRecursively();
}

void testQualityAutomationDoesNotTruncateMacroUndo() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto& quality = *processor.parameters.getParameter("quality");
    require(yin != nullptr, "yin slider missing");
    EditorTestAccess::dragStarted(*yin);
    yin->setValue(0.4, juce::sendNotificationSync);
    quality.setValueNotifyingHost(quality.convertTo0to1(2.0f));
    require(quality.getCurrentValueAsText().equalsIgnoreCase("High"), "setup: automation did not move quality");
    yin->setValue(0.8, juce::sendNotificationSync);
    EditorTestAccess::dragEnded(*yin);
    processor.performUndo();
    require(std::abs(yin->getValue()) < 1.0e-4 && quality.getCurrentValueAsText().equalsIgnoreCase("High"),
            "undo did not restore YIN's full drag without changing host automation");
    processor.performRedo();
    require(std::abs(yin->getValue() - 0.8) < 1.0e-4, "redo did not restore YIN's full drag");
}

void testQualityNoOpArrowDoesNotArmAutomationUndo() {
    YinYengAudioProcessor processor;
    processor.parameters.getParameter("quality")->setValueNotifyingHost(
        processor.parameters.getParameter("quality")->convertTo0to1(2.0f));
    YinYengAudioProcessorEditor editor(processor);
    auto* quality = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "quality"));
    auto& parameter = *processor.parameters.getParameter("quality");
    require(quality != nullptr, "quality control missing");
    require(quality->getSelectedItemIndex() == 2 && !processor.canUndo()
                && parameter.getCurrentValueAsText().equalsIgnoreCase("High"),
            "setup: quality did not start at High without Undo");
    require(quality->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)), "no-op RIGHT was not consumed");
    parameter.setValueNotifyingHost(parameter.convertTo0to1(0.0f));
    require(parameter.getCurrentValueAsText().equalsIgnoreCase("Eco") && !processor.canUndo()
                && quality->getSelectedId() == 1,
            "automation created an Undo entry or failed to update QUALITY");
}

void testStateRestoreSyncsBrowserBeforeDragEnd() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(yin != nullptr && browser != nullptr, "setup: browser or YIN slider missing");
    YinYengAudioProcessor source;
    source.parameters.getParameter("yin")->setValueNotifyingHost(0.8f);
    require(source.saveUserPreset("Restored", true), "setup: source user preset save failed");
    juce::MemoryBlock state;
    source.getStateInformation(state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    require(processor.getSelectedUserPresetName() == "Restored", "setup: restore did not select user preset");
    EditorTestAccess::dragEnded(*yin);
    require(processor.getSelectedUserPresetName() == "Restored" && browser->getSelectedId() == 1000,
            "drag end cleared a valid restored user preset selection before the timer");
    EditorTestAccess::tick(editor);
    require(processor.getSelectedUserPresetName() == "Restored" && browser->getSelectedId() == 1000,
            "restored user preset selection did not survive the timer");
}

void testSameNameUserPresetRestoreRefreshesSavedBaseline() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    processor.parameters.getParameter("yin")->setValueNotifyingHost(0.2f);
    require(EditorTestAccess::saveAs(editor, "Shared"), "setup: editor user preset save failed");
    YinYengAudioProcessor source;
    source.parameters.getParameter("yin")->setValueNotifyingHost(0.8f);
    require(source.saveUserPreset("Shared", true), "setup: restored user preset save failed");
    juce::MemoryBlock state;
    source.getStateInformation(state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    EditorTestAccess::tick(editor);
    require(processor.getSelectedUserPresetName() == "Shared"
                && std::abs(processor.parameters.getRawParameterValue("yin")->load() - 0.8f) < 1.0e-4f
                && !EditorTestAccess::isPresetModified(editor),
            "same-name restored user preset kept the previous session baseline");
}

void testUserPresetModifiedDotUsesSavedValues() {
    YinYengAudioProcessor processor;
    {
        YinYengAudioProcessorEditor editor(processor);
        auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
        auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(yin != nullptr && browser != nullptr, "setup: YIN slider or browser missing");
        {
            const juce::Slider::ScopedDragNotification drag(*yin);
            yin->setValue(0.2, juce::sendNotificationSync);
        }
        require(EditorTestAccess::saveAs(editor, "Clean"), "setup: user preset save failed");
        {
            const juce::Slider::ScopedDragNotification drag(*yin);
            yin->setValue(0.8, juce::sendNotificationSync);
        }
        require(std::abs(yin->getValue() - 0.8) < 1.0e-4 && EditorTestAccess::isPresetModified(editor),
                "editing a user preset did not show the modified indicator");
        processor.setCurrentProgram(1);
        EditorTestAccess::tick(editor);
        require(!EditorTestAccess::isPresetModified(editor), "factory preset retained the user modified marker");
        processor.performUndo();
        EditorTestAccess::tick(editor);
        require(processor.getSelectedUserPresetName() == "Clean" && browser->getSelectedId() == 1000
                    && std::abs(yin->getValue() - 0.8) < 1.0e-4 && EditorTestAccess::isPresetModified(editor),
                "undoing to the modified user preset lost selection or the modified indicator");
        processor.performUndo();
        EditorTestAccess::tick(editor);
        require(std::abs(yin->getValue() - 0.2) < 1.0e-4 && !EditorTestAccess::isPresetModified(editor),
                "user preset stayed modified at its saved value");
        processor.performRedo();
        EditorTestAccess::tick(editor);
        require(std::abs(yin->getValue() - 0.8) < 1.0e-4 && EditorTestAccess::isPresetModified(editor),
                "redo of a user preset edit lost the modified indicator");
    }
    YinYengAudioProcessorEditor reopened(processor);
    require(EditorTestAccess::isPresetModified(reopened),
            "reopened editor cleared the modified indicator of a dirty user preset");
    auto* reopenedYin = dynamic_cast<juce::Slider*>(findByIdRecursive(reopened, "yinMacro"));
    require(reopenedYin != nullptr, "setup: reopened YIN slider missing");
    reopenedYin->setValue(0.2f, juce::sendNotificationSync);
    EditorTestAccess::tick(reopened);
    require(!EditorTestAccess::isPresetModified(reopened),
            "restoring the saved user preset value after reopening left it marked modified");
}

void testABToggleClearsBrowserSelectionOfUserPreset() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* ab = dynamic_cast<juce::TextButton*>(findByIdRecursive(editor, "abToggle"));
    auto* browser = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "presetBrowser"));
    require(ab != nullptr && browser != nullptr && EditorTestAccess::saveAs(editor, "Compare"),
            "setup: A/B toggle, browser, or preset missing");
    ab->onClick();
    require(processor.isSlotBActive() && browser->getSelectedId() == 0 && browser->getText() != "Compare"
                && browser->indexOfItemId(100000) < 0,
            "A/B toggle kept the previous slot's user preset browser selection or delete item");
}

void testRotarySliderArrowKeysCreateUndoStep() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    auto* mix = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "mix"));
    require(mix != nullptr, "mix slider missing");
    mix->setValue(0.25, juce::sendNotificationSync);
    require(mix->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)), "focused slider did not handle RIGHT");
    const auto adjusted = mix->getValue();
    require(adjusted > 0.25 && processor.canUndo(), "slider arrow key did not create an Undo step");
    require(!mix->keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)),
            "slider consumed Cmd+Z instead of letting it navigate");
    processor.performUndo();
    require(std::abs(mix->getValue() - 0.25) < 1.0e-6, "Undo did not restore the arrow-key knob value");
}
}

int main() {
#ifdef _WIN32
    _putenv_s("YINYENG_USER_PRESET_DIR", "none");
#else
    setenv("YINYENG_USER_PRESET_DIR", "none", 1);
#endif
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    testEditorExposesEveryRequiredControlAtAllSizes();
    testAutoGainKeepsItsCaptionAtAllSizes();
    testResponsiveReadouts();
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
    testOutputTapeCaptionInvalidatesOnCrossing();
    testBypassInvalidatesMacroTitles();
    testHarmonicPreviewSanitisesAndClosesTheCycle();
    testMeterBedUsesTrackColour();
    testLinkedYangIsDimmed();
    testUserPresetSelectionSurvivesRefreshAndFactoryReapplies();
    testHostProgramChangeReleasesUserPresetSentinel();
    testMacroPercentIsAlwaysVisibleAndEditable();
    testHarmonicPreviewReflectsParametersAndInvalidates();
    testLevelReadoutsFollowThePeaks();
    testLinkDrivesTheYangKnob();
    testLinkInitialStateAndYangAutomationKeepYangTextSynced();
    testSavingAfterFactoryPresetReclaimsOnSameProgramRestore();
    testSliderTextFormattingAndParsing();
    testBottomStripCharacterTogglesAreCentredBetweenDividers();
    testHeaderButtonsMeetMinimumClickTarget();
    testMeterScaleLabelsNeverCrowdAtAnySize();
    testPresetStepInitAndModifiedIndicator();
    testUndoRedoAndABControlsAndIdleQuietness();
    testEditorSizePersistsAcrossReopen();
    testAlertWindowAndTextEditorUseDarkTheme();
    testMeterClickClearsClipAndHasTooltip();
    testAltClickResetsRotarySlider();
    testUndoOfSingleParameterAndFactorySelection();
    testUndoSurvivesPresetToUserRoundTrip();
    testPresetPopupSeesPresetSavedByAnotherInstance();
    testClipboardRoundTripKeepsParameterPrecision();
    testFailedSaveLeavesBrowserUnchanged();
    testQualityKeyboardChangesAreUndoable();
    testDeletedUserPresetClearsBrowserSelection();
    testQualityAutomationDoesNotTruncateMacroUndo();
    testQualityNoOpArrowDoesNotArmAutomationUndo();
    testStateRestoreSyncsBrowserBeforeDragEnd();
    testSameNameUserPresetRestoreRefreshesSavedBaseline();
    testUserPresetModifiedDotUsesSavedValues();
    testABToggleClearsBrowserSelectionOfUserPreset();
    testRotarySliderArrowKeysCreateUndoStep();
    std::cout << "PASS: editor contract\n";
    return EXIT_SUCCESS;
}
