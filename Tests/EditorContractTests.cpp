#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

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
        "bypass", "presetBrowser", "inputMeter", "outputMeter", "compensationReadout"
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
}

int main() {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    testEditorExposesEveryRequiredControlAtAllSizes();
    testMacrosStayEqualAndBalancedAcrossSizes();
    testNoVisibleControlsOverlap();
    testControlsAreAccessibleAndBoundToParameters();
    testLegacyControlsAreGone();
    testPresetBrowserListsTheFactoryBank();
    std::cout << "PASS: editor contract\n";
    return EXIT_SUCCESS;
}
