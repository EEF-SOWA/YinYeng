#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

struct EditorTestAccess {
    static void tick(YinYengAudioProcessorEditor& editor) { editor.timerCallback(); }
    static void advance(YinYengAudioProcessorEditor& editor, double seconds) { editor.advanceKnobMotion(seconds); }
    static bool motionActive(const YinYengAudioProcessorEditor& editor) { return editor.isKnobMotionActive(); }
    static juce::Rectangle<int> emblem(const YinYengAudioProcessorEditor& editor) { return editor.emblemBox; }
    static juce::Rectangle<int> trimModule(const YinYengAudioProcessorEditor& editor) { return editor.trimModule; }
    static juce::Rectangle<int> toggleModule(const YinYengAudioProcessorEditor& editor) { return editor.toggleModule; }
    static juce::Rectangle<int> qualityModule(const YinYengAudioProcessorEditor& editor) { return editor.qualityModule; }
    static juce::Rectangle<int> yinModule(const YinYengAudioProcessorEditor& editor) { return editor.yinModule; }
    static juce::Rectangle<int> yangModule(const YinYengAudioProcessorEditor& editor) { return editor.yangModule; }
    static float smallestCaption(const YinYengAudioProcessorEditor& editor) {
        auto smallest = 1000.0f;
        for (const auto& caption : editor.captions)
            smallest = juce::jmin(smallest, caption.size);
        return smallest;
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
// macro value change actually invalidates the editor-painted taiji emblem.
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
        "analogFinish", "bypass", "link", "presetBrowser", "skinSelector", "inputMeter", "outputMeter", "compensationReadout"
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
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(820, 560);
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
            require(!first.intersects(second), "two identified editor controls overlap at the minimum size");
        }
    }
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
    require(dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "skinSelector")) != nullptr,
            "skinSelector is not a combo box");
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
}

void testSkinSelectorChangesOnlyTheEditorPalette() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    auto* selector = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "skinSelector"));
    require(selector != nullptr, "skinSelector is missing");
    require(selector->getNumItems() == 5, "skinSelector does not expose five skins");

    std::vector<float> parametersBefore;
    for (auto* parameter : processor.getParameters())
        parametersBefore.push_back(parameter->getValue());
    const auto* lookAndFeel = dynamic_cast<const YinYengLookAndFeel*>(&selector->getLookAndFeel());
    require(lookAndFeel != nullptr, "skinSelector is not using the YinYeng look and feel");
    const auto jade = lookAndFeel->getPalette();

    for (const auto id : { 2, 3, 4, 5, 1 }) {
        selector->setSelectedId(id, juce::sendNotificationSync);
        require(static_cast<int>(lookAndFeel->getSkin()) == id - 1,
                "skin selection did not activate the requested palette");
        const auto& palette = lookAndFeel->getPalette();
        const bool isJade = id == 1;
        require((palette.yinTint == jade.yinTint) == isJade,
                "skin selection did not update the accent");
        require((palette.yinTrack == jade.yinTrack) == isJade
                    && (palette.yangTrack == jade.yangTrack) == isJade
                    && (palette.yinPanelTop == jade.yinPanelTop) == isJade
                    && (palette.yinPanelBottom == jade.yinPanelBottom) == isJade
                    && (palette.toggleLampOff == jade.toggleLampOff) == isJade,
                "skin selection left a surface colour unchanged");
        for (int index = 0; index < processor.getParameters().size(); ++index)
            require(processor.getParameters()[index]->getValue() == parametersBefore[index],
                    "skin selection changed an audio parameter");
    }
}

// Regression guard: the taiji emblem is painted by the editor between the two
// macros. Slider attachments only invalidate the slider bounds, so without an
// explicit repaint the emblem would freeze until an unrelated redraw occurred.
void testMacroChangesInvalidateTheTaijiEmblem() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.setVisible(true);
    editor.resized();

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    require(yin != nullptr && yang != nullptr, "macro sliders are missing");

    const auto emblemGap = juce::Rectangle<int>(yin->getRight(), yin->getY(),
                                                yang->getX() - yin->getRight(), yin->getHeight());
    require(!emblemGap.isEmpty(), "the taiji emblem gap collapsed");

    auto recorder = std::make_unique<InvalidationRecorder>();
    auto* raw = recorder.get();
    editor.setCachedComponentImage(recorder.release());

    raw->reset();
    yin->setValue(0.85, juce::sendNotificationSync);
    require(raw->covers(emblemGap), "changing yin did not invalidate the taiji emblem area");

    raw->reset();
    yang->setValue(0.35, juce::sendNotificationSync);
    require(raw->covers(emblemGap), "changing yang did not invalidate the taiji emblem area");

    editor.setCachedComponentImage(nullptr);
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

// Spacing contract (UI polish 2026-10-23): mirrored modules, equal strip
// gaps, LINK clear of the emblem, one header row and a 10 pt caption floor.
void testLayoutSpacingIsUniform() {
    const std::vector<juce::Point<int>> sizes { { 820, 560 }, { 980, 640 }, { 1180, 760 } };
    for (const auto& size : sizes) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        const auto trim = EditorTestAccess::trimModule(editor);
        const auto toggles = EditorTestAccess::toggleModule(editor);
        const auto quality = EditorTestAccess::qualityModule(editor);
        require(trim.getX() == size.x - quality.getRight(), "the utility strip is not mirrored");
        require(trim.getWidth() == quality.getWidth(), "the outer strip modules differ in width");
        require(std::abs(toggles.getWidth() - trim.getWidth()) <= 4, "the strip modules are not equal width");
        require(toggles.getX() - trim.getRight() == quality.getX() - toggles.getRight(),
                "the gaps between strip modules differ");

        const auto yin = EditorTestAccess::yinModule(editor);
        const auto yang = EditorTestAccess::yangModule(editor);
        require(yin.getX() == size.x - yang.getRight(), "the macro modules are not mirrored");
        require(yin.getY() - (trim.getBottom() - trim.getHeight()) != 0, "stage and strip collapsed");

        auto* link = findByIdRecursive(editor, "link");
        require(link != nullptr, "link is missing");
        const auto emblem = EditorTestAccess::emblem(editor);
        require(!link->getBounds().intersects(emblem) && link->getY() >= emblem.getBottom(),
                "LINK is drawn over the taiji emblem");

        auto* autoGain = findByIdRecursive(editor, "autoGain");
        auto* analog = findByIdRecursive(editor, "analogFinish");
        auto* bypass = findByIdRecursive(editor, "bypass");
        require(autoGain->getWidth() == analog->getWidth() && analog->getWidth() == bypass->getWidth(),
                "the switch row has unequal widths");
        require(analog->getWidth() >= 120, "the ANALOG FINISH switch is too narrow to read");
        require(dynamic_cast<juce::Button*>(analog)->getButtonText().isNotEmpty(), "ANALOG FINISH has no label");

        auto* preset = findByIdRecursive(editor, "presetBrowser");
        auto* skin = findByIdRecursive(editor, "skinSelector");
        auto* save = findByIdRecursive(editor, "savePreset");
        require(preset->getY() == skin->getY() && skin->getY() == save->getY(),
                "header controls are not on one row");

        auto* inMeter = findByIdRecursive(editor, "inputMeter");
        auto* outMeter = findByIdRecursive(editor, "outputMeter");
        require(inMeter->getBounds().getY() == outMeter->getBounds().getY()
                    && inMeter->getHeight() == outMeter->getHeight(), "the meters are not aligned");
        require(inMeter->getX() == size.x - outMeter->getRight(), "the meters are not mirrored");

        require(EditorTestAccess::smallestCaption(editor) >= 10.0f, "a caption is below the 10 pt floor");
    }
}

// Copy honesty (2026-10-24): the tier selector used to promise that all three
// tiers trade CPU for oversampling headroom and alias rejection. Measurement
// on HEAD 3f7a961 says the tiers share one engine, differ only in oversampling
// depth, carry identical harmonic content and sine gain, and cost about
// 21x / 10.7x / 5.5x realtime. The old sentence sold a difference the product
// does not measure. Guard the wording: a future change that re-introduces the
// "each tier buys alias rejection" claim must update the measurement evidence
// first.
// Evidence: docs/plans/2026-10-24-eco-tier-decision.md and
// docs/validation/2026-10-24-eco-tier-honesty/REPORT.md
void testQualityCopyDescribesTheMeasuredTiers() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    auto* quality = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "quality"));
    require(quality != nullptr, "quality is missing");

    const auto tooltip = quality->getTooltip();
    require(tooltip.isNotEmpty(), "quality has no tooltip");
    // The retired sentence sold each tier a CPU/alias trade. Measurement on
    // HEAD shows the tiers differ only by oversampling depth, so the sentence
    // must not come back, and no per-tier voicing or alias claim may replace it.
    require(!tooltip.contains("trade CPU for oversampling headroom"),
            "the quality tooltip promises a CPU/alias trade the tiers do not deliver");
    require(!tooltip.contains("voicing") && !tooltip.contains("character than"),
            "the quality tooltip implies a per-tier voicing that measurement does not show");
    require(!tooltip.contains("alias"), "the quality tooltip claims per-tier alias rejection");
    require(tooltip.contains("same engine"), "the quality tooltip does not say the tiers share one engine");
    require(tooltip.contains("oversampled"), "the quality tooltip does not say what the tiers change");
    require(tooltip.contains("same latency"), "the quality tooltip drops the equal-latency contract");
    require(tooltip.contains("same in all three") || tooltip.contains("measure the same"),
            "the quality tooltip does not say tone and harmonics measure the same in all three tiers");

    // The three named tiers stay in place; this change is about honest words,
    // not about deleting a mode.
    require(quality->getNumItems() == 3, "the quality selector no longer offers three tiers");
    require(quality->getItemText(0) == "ECO" && quality->getItemText(1) == "NORMAL"
                && quality->getItemText(2) == "HIGH",
            "the quality selector no longer offers ECO, NORMAL and HIGH");
}

// Knob motion is display-only: it eases toward the value, lands on it
// exactly, stops when settled and never writes back to the parameter.
void testKnobMotionEasesSettlesAndLeavesParametersAlone() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();
    require(!EditorTestAccess::motionActive(editor), "knob motion runs while nothing changed");

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    require(yin != nullptr, "yinMacro is missing");
    const auto shown = [yin] { return static_cast<float>(static_cast<double>(yin->getProperties()["yyDisplayPos"])); };
    const auto start = shown();
    yin->setValue(start < 0.5f ? 0.9 : 0.1, juce::sendNotificationSync);
    const auto target = static_cast<float>(yin->valueToProportionOfLength(yin->getValue()));
    require(EditorTestAccess::motionActive(editor), "a value change did not start the knob motion");
    require(juce::exactlyEqual(shown(), start), "the drawn position jumped before easing");

    EditorTestAccess::advance(editor, 1.0 / 60.0);
    const auto first = shown();
    require(std::abs(first - start) > 0.0f && std::abs(target - first) < std::abs(target - start),
            "the drawn position did not ease toward the value");
    require(std::abs(target - first) > 0.5f * std::abs(target - start),
            "an automation-style change jumped instead of gliding");

    for (int frame = 0; frame < 90; ++frame)
        EditorTestAccess::advance(editor, 1.0 / 60.0);
    require(juce::exactlyEqual(shown(), target), "the drawn position did not settle exactly on the value");
    require(!EditorTestAccess::motionActive(editor), "knob motion kept running after settling");
    require(std::abs(processor.parameters.getRawParameterValue("yin")->load() - static_cast<float>(yin->getValue())) < 1.0e-6f,
            "knob motion altered the parameter");
}
}

int main() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    testEditorExposesEveryRequiredControlAtAllSizes();
    testMacrosStayEqualAndBalancedAcrossSizes();
    testNoVisibleControlsOverlap();
    testControlsAreAccessibleAndBoundToParameters();
    testLegacyControlsAreGone();
    testPresetBrowserListsTheFactoryBank();
    testSkinSelectorChangesOnlyTheEditorPalette();
    testMacroChangesInvalidateTheTaijiEmblem();
    testUserPresetSelectionSurvivesRefreshAndFactoryReapplies();
    testLayoutSpacingIsUniform();
    testQualityCopyDescribesTheMeasuredTiers();
    testKnobMotionEasesSettlesAndLeavesParametersAlone();
    std::cout << "PASS: editor contract\n";
    return EXIT_SUCCESS;
}
