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
    static const auto& captions(const YinYengAudioProcessorEditor& editor) { return editor.captions; }
    static juce::Rectangle<int> stageArea(const YinYengAudioProcessorEditor& editor) { return editor.stageArea; }
    static juce::Rectangle<int> headerArea(const YinYengAudioProcessorEditor& editor) { return editor.headerArea; }
    static juce::Rectangle<int> balanceCaption(const YinYengAudioProcessorEditor& editor) { return editor.balanceCaptionArea(); }
    static juce::Font captionFont(const YinYengAudioProcessorEditor& editor, float size) {
        return editor.lookAndFeel.captionFont(size, true);
    }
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
        const juce::Point<int> emblemCentre { (yin->getRight() + yang->getX()) / 2, yin->getBounds().getCentreY() };
        require(link->getY() > emblemCentre.y + 40, "the LINK control covers the taiji emblem");
        require(link->getBottom() <= yin->getBottom() + 24, "the LINK control left the emblem's strip");
        require(!link->getBounds().intersects(EditorTestAccess::balanceCaption(editor)),
                "the LINK control covers the BALANCE caption");
    }
}

void testMacroTextStaysInsideTheTaijiField() {
    for (const auto& size : { juce::Point<int> { 820, 560 }, { 820, 760 }, { 980, 640 }, { 1180, 560 }, { 1180, 760 } }) {
        YinYengAudioProcessor processor;
        YinYengAudioProcessorEditor editor(processor);
        editor.setSize(size.x, size.y);
        editor.resized();

        // The ellipse paint() hands to drawTaijiField: stage width by 1.16x stage height.
        const auto stage = EditorTestAccess::stageArea(editor).toFloat();
        const auto inside = [&](juce::Rectangle<float> area) {
            const auto centre = stage.getCentre();
            const auto dx = std::max(std::abs(area.getX() - centre.x), std::abs(area.getRight() - centre.x))
                            / (stage.getWidth() * 0.5f);
            const auto dy = std::max(std::abs(area.getY() - centre.y), std::abs(area.getBottom() - centre.y))
                            / (stage.getHeight() * 0.58f);
            return dx * dx + dy * dy <= 1.0f;
        };

        int checked = 0;
        for (const auto& caption : EditorTestAccess::captions(editor)) {
            if (caption.text != "YIN" && caption.text != "YANG"
                && caption.text != "ODD HARMONICS" && caption.text != "EVEN HARMONICS")
                continue;
            const auto font = EditorTestAccess::captionFont(editor, caption.size);
            const auto text = caption.area.toFloat().withSizeKeepingCentre(
                juce::GlyphArrangement::getStringWidth(font, caption.text), font.getHeight());
            require(inside(text), "a macro caption crosses the taiji background");
            ++checked;
        }
        require(checked == 4, "a macro caption is missing");

        for (const auto& id : { "yinMacro", "yangMacro" }) {
            auto* slider = findByIdRecursive(editor, id);
            require(slider != nullptr, "a macro control is missing");
            for (auto* child : slider->getChildren())
                if (dynamic_cast<juce::Label*>(child) != nullptr)
                    require(inside(editor.getLocalArea(slider, child->getBounds()).toFloat()),
                            "a macro percentage crosses the taiji background");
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
    // The stage field and the header stamp are painted from the macro values too.
    const auto stage = EditorTestAccess::stageArea(editor);
    require(raw->covers(stage.withHeight(1).translated(0, -(stage.getHeight() * 8 / 100))),
            "changing yin left the taiji field stale");
    require(raw->covers(EditorTestAccess::headerArea(editor).withWidth(34)),
            "changing yin left the header stamp stale");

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

void testMacroPercentOnlyShowsWhileMoving() {
    YinYengAudioProcessor processor;
    YinYengAudioProcessorEditor editor(processor);
    editor.setSize(980, 640);
    editor.resized();

    auto* yin = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yinMacro"));
    auto* yang = dynamic_cast<juce::Slider*>(findByIdRecursive(editor, "yangMacro"));
    auto* skin = dynamic_cast<juce::ComboBox*>(findByIdRecursive(editor, "skinSelector"));
    require(yin != nullptr && yang != nullptr && skin != nullptr, "a control is missing");

    // Looked up each time: a skin change recreates the box.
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
    yang->onDragStart();
    require(alpha(*yang) == 0.0f, "a disabled YANG showed the percentage");
    link->setValueNotifyingHost(0.0f);

    skin->setSelectedId(5, juce::sendNotificationSync);
    require(alpha(*yin) == 0.0f, "a skin change left the new percentage box visible");
    press();
    release();
    require(alpha(*yin) == 1.0f, "the percentage box stopped responding after a skin change");
    ticks(hold);
    require(alpha(*yin) == 0.0f, "the percentage box stopped fading after a skin change");
}
}

int main() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    testEditorExposesEveryRequiredControlAtAllSizes();
    testMacrosStayEqualAndBalancedAcrossSizes();
    testNoVisibleControlsOverlap();
    testCaptionsAndLinkStayClearAtEverySize();
    testMacroTextStaysInsideTheTaijiField();
    testControlsAreAccessibleAndBoundToParameters();
    testLegacyControlsAreGone();
    testPresetBrowserListsTheFactoryBank();
    testSkinSelectorChangesOnlyTheEditorPalette();
    testMacroChangesInvalidateTheTaijiEmblem();
    testUserPresetSelectionSurvivesRefreshAndFactoryReapplies();
    testMacroPercentOnlyShowsWhileMoving();
    std::cout << "PASS: editor contract\n";
    return EXIT_SUCCESS;
}
