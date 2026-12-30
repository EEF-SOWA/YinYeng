#include "PresetBrowser.h"
#include "PluginProcessor.h"
#include "Presets/FactoryPresets.h"

namespace yinyeng::ui {

PresetBrowser::PresetBrowser(YinYengAudioProcessor& p, juce::Component& owner,
                             juce::ComboBox& combo, juce::TextButton& save)
    : processor(p), parent(owner), browser(combo), saveButton(save) {}

PresetBrowser::~PresetBrowser() {
    // Invalidate pending modal callbacks and dismiss open dialogs before the editor goes.
    masterReference.clear();
    if (activeSaveDialog != nullptr)
        activeSaveDialog->exitModalState(0);
    overwriteDialog = {};
    browser.onChange = nullptr;
    saveButton.onClick = nullptr;
}

void PresetBrowser::initialise() {
    buildBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
}

void PresetBrowser::connect() {
    browser.onChange = [this] { onSelectionChanged(); };
    saveButton.onClick = [this] { promptSave(); };
}

void PresetBrowser::onSelectionChanged() {
    const auto selectedId = browser.getSelectedId();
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
}

void PresetBrowser::buildBrowser() {
    browser.clear(juce::dontSendNotification);
    const auto presets = yinyeng::presets::all();
    auto lastCategory = static_cast<int>(-1);
    presetItemCount = 0;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto category = static_cast<int>(presets[i].category);
        if (category != lastCategory) {
            lastCategory = category;
            const char* headings[] = { "VOCAL", "DRUM", "BUS", "INSTRUMENT", "CREATIVE" };
            const auto index = juce::jlimit(0, 4, category);
            browser.addSectionHeading(headings[index]);
        }
        browser.addItem(processor.getProgramName(static_cast<int>(i)), static_cast<int>(i) + 1);
        ++presetItemCount;
    }

    userPresetNames = processor.listUserPresets();
    if (!userPresetNames.isEmpty()) {
        browser.addSectionHeading("USER");
        for (int i = 0; i < userPresetNames.size(); ++i)
            browser.addItem(userPresetNames[i], userPresetIdBase + i);
    }
}

void PresetBrowser::refreshSelection() {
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
        if (browser.getSelectedId() != 0)
            browser.setSelectedId(0, juce::dontSendNotification);
        return;
    }
    if (program == lastProgram)
        return;
    lastProgram = program;
    if (program >= 0 && program < presetItemCount)
        browser.setSelectedId(program + 1, juce::dontSendNotification);
}

void PresetBrowser::syncUserPresetListIfNeeded() {
    if (processor.getUserPresetListGeneration() != seenUserPresetGeneration) {
        seenUserPresetGeneration = processor.getUserPresetListGeneration();
        syncUserPresetList();
    }
}

void PresetBrowser::syncUserPresetList() {
    const auto selectedName = browser.getText();
    const auto userOwned = lastProgram == userPresetSentinel;
    buildBrowser();
    const auto userIndex = userPresetNames.indexOf(selectedName);
    if (userOwned && userIndex >= 0)
        browser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
    else
        lastProgram = -1;
    refreshSelection();
}

void PresetBrowser::saveAs(const juce::String& name) {
    processor.saveUserPreset(name);
    buildBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
    // The new save becomes the browser's current entry, exactly like the
    // onChange path: park the factory index on the sentinel so the
    // refresh timer does not snap back to the stale factory entry.
    sentinelFactoryGeneration = processor.getFactoryPresetGeneration();
    lastProgram = userPresetSentinel;
    const auto userIndex = userPresetNames.indexOf(name);
    if (userIndex >= 0)
        browser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
}

void PresetBrowser::promptSave() {
    if (activeSaveDialog != nullptr)
        activeSaveDialog->exitModalState(0);
    overwriteDialog = {};
    auto* dialog = new juce::AlertWindow("Save user preset",
                                         "Store the current settings as a user preset.",
                                         juce::MessageBoxIconType::NoIcon, &parent);
    activeSaveDialog = dialog;
    dialog->addTextEditor("presetName", "", "Preset name:");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeSelf = juce::WeakReference<PresetBrowser>(this),
         safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog)](int result) {
            if (result == 0 || safeSelf == nullptr || safeDialog == nullptr)
                return;
            const auto name = safeDialog->getTextEditorContents("presetName").trim();
            if (name.isEmpty())
                return;
            auto* self = safeSelf.get();
            if (!self->processor.listUserPresets().contains(name)) {
                self->saveAs(name);
                return;
            }
            const auto options = juce::MessageBoxOptions::makeOptionsOkCancel(
                juce::MessageBoxIconType::WarningIcon, "Overwrite user preset",
                "A user preset named \"" + name + "\" already exists. Overwrite it?",
                "Overwrite", "Cancel", &self->parent);
            self->overwriteDialog = juce::AlertWindow::showScopedAsync(
                options, [safeSelf, name](int overwrite) {
                    if (overwrite != 0 && safeSelf != nullptr)
                        safeSelf->saveAs(name);
                });
        }), true);
}

} // namespace yinyeng::ui
