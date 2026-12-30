#include "PresetBrowser.h"
#include "ParameterIds.h"
#include "PluginProcessor.h"
#include "Presets/FactoryPresets.h"

#include <cmath>
#include <cstring>

namespace yinyeng::ui {

namespace {
constexpr const char* kBrowserTooltip = "Factory presets grouped by source, plus your saved user presets under USER.";

struct StepEntry {
    bool isUser = false;
    int factoryIndex = -1;
    juce::String userName;
};
} // namespace

PresetBrowser::PresetBrowser(YinYengAudioProcessor& p, juce::Component& owner,
                             juce::ComboBox& combo, juce::TextButton& save,
                             juce::TextButton& prev, juce::TextButton& next)
    : processor(p), parent(owner), browser(combo), saveButton(save),
      prevButton(prev), nextButton(next) {}

PresetBrowser::~PresetBrowser() {
    // Invalidate pending modal callbacks and detach LookAndFeel before the editor dies.
    masterReference.clear();
    dismissDialogs();
    browser.onChange = nullptr;
    saveButton.onClick = nullptr;
    prevButton.onClick = nullptr;
    nextButton.onClick = nullptr;
}

void PresetBrowser::dismissDialogs() {
    for (auto* slot : { &activeSaveDialog, &overwriteDialog, &deleteDialog }) {
        if (*slot != nullptr) {
            (*slot)->setLookAndFeel(nullptr);
            (*slot)->exitModalState(0);
            *slot = nullptr;
        }
    }
}

void PresetBrowser::showThemedConfirm(const juce::String& title, const juce::String& message,
                                      const juce::String& okText, const juce::String& cancelText,
                                      juce::Component::SafePointer<juce::AlertWindow>& slot,
                                      std::function<void(int)> callback) {
    dismissDialogs();
    auto* dialog = new juce::AlertWindow(title, message, juce::MessageBoxIconType::WarningIcon, &parent);
    dialog->setLookAndFeel(&parent.getLookAndFeel());
    dialog->addButton(okText, 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(cancelText, 0, juce::KeyPress(juce::KeyPress::escapeKey));
    slot = dialog;
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeSelf = juce::WeakReference<PresetBrowser>(this),
         safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog),
         cb = std::move(callback)](int result) mutable {
            if (safeDialog != nullptr)
                safeDialog->setLookAndFeel(nullptr);
            if (safeSelf != nullptr)
                cb(result);
        }), true);
}

void PresetBrowser::initialise() {
    buildBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
}

void PresetBrowser::connect() {
    browser.onChange = [this] { onSelectionChanged(); };
    saveButton.onClick = [this] { promptSave(); };
    prevButton.onClick = [this] { stepPreset(-1); };
    nextButton.onClick = [this] { stepPreset(1); };
}

void PresetBrowser::captureSnapshotFromProcessor() {
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        if (const auto* parameter = processor.parameters.getParameter(yinyeng::params::kAll[i]))
            presetSnapshot[i] = parameter->convertFrom0to1(parameter->getValue());
        else
            presetSnapshot[i] = 0.0f;
    }
    hasPresetSnapshot = true;
}

void PresetBrowser::captureSnapshotFromFactory(int index) {
    const auto presets = yinyeng::presets::all();
    if (index < 0 || index >= static_cast<int>(presets.size())) {
        hasPresetSnapshot = false;
        return;
    }
    const auto& preset = presets[static_cast<std::size_t>(index)];
    for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
        const auto* id = yinyeng::params::kAll[i];
        if (std::strcmp(id, yinyeng::params::kYin) == 0) presetSnapshot[i] = preset.yin;
        else if (std::strcmp(id, yinyeng::params::kYang) == 0) presetSnapshot[i] = preset.yang;
        else if (std::strcmp(id, yinyeng::params::kInput) == 0) presetSnapshot[i] = preset.inputDb;
        else if (std::strcmp(id, yinyeng::params::kMix) == 0) presetSnapshot[i] = preset.mix;
        else if (std::strcmp(id, yinyeng::params::kOutput) == 0) presetSnapshot[i] = preset.outputDb;
        else if (std::strcmp(id, yinyeng::params::kAutoGain) == 0) presetSnapshot[i] = preset.autoGain ? 1.0f : 0.0f;
        else if (std::strcmp(id, yinyeng::params::kQuality) == 0) presetSnapshot[i] = static_cast<float>(preset.quality);
        else presetSnapshot[i] = 0.0f;
    }
    hasPresetSnapshot = true;
}

void PresetBrowser::captureSnapshotFromUser(const juce::String& name) {
    YinYengAudioProcessor::ParameterSnapshot saved;
    if (processor.readUserPresetSnapshot(name, saved)) {
        presetSnapshot = saved.values;
        hasPresetSnapshot = true;
    } else {
        captureSnapshotFromProcessor();
    }
}

void PresetBrowser::updateModifiedState() {
    bool modified = false;
    if (hasPresetSnapshot) {
        for (std::size_t i = 0; i < yinyeng::params::kAll.size(); ++i) {
            const auto* id = yinyeng::params::kAll[i];
            if (std::strcmp(id, yinyeng::params::kBypass) == 0)
                continue;
            if (const auto* parameter = processor.parameters.getParameter(id)) {
                const auto live = parameter->convertFrom0to1(parameter->getValue());
                if (std::abs(live - presetSnapshot[i]) > 1.0e-4f) {
                    modified = true;
                    break;
                }
            }
        }
    }
    if (modified == presetModified)
        return;
    presetModified = modified;
    browser.getProperties().set("presetModified", modified);
    browser.resized();
    browser.setTooltip(modified ? juce::String(kBrowserTooltip) + " (modified)" : juce::String(kBrowserTooltip));
    browser.repaint();
}

void PresetBrowser::onSelectionChanged() {
    const auto selectedId = browser.getSelectedId();
    if (selectedId == initPresetId) {
        processor.resetParametersToDefault();
        lastProgram = -1;
        activeUserPresetName.clear();
        hasPresetSnapshot = false;
        if (deleteItemPresent)
            buildBrowser();
        browser.setSelectedId(0, juce::dontSendNotification);
        updateModifiedState();
        return;
    }
    if (selectedId == deleteCurrentPresetId) {
        const auto userIndex = userPresetNames.indexOf(activeUserPresetName);
        browser.setSelectedId(userIndex >= 0 ? userPresetIdBase + userIndex : 0, juce::dontSendNotification);
        promptDeleteCurrent();
        return;
    }
    if (selectedId >= userPresetIdBase && selectedId < deleteCurrentPresetId) {
        const auto userIndex = selectedId - userPresetIdBase;
        if (userIndex < userPresetNames.size()) {
            const auto chosen = userPresetNames[userIndex];
            if (processor.loadUserPreset(chosen)) {
                // Park on the sentinel so the refresh timer keeps the user entry selected.
                lastProgram = userPresetSentinel;
                activeUserPresetName = chosen;
                captureSnapshotFromUser(chosen);
                buildBrowser();
                const auto updatedIndex = userPresetNames.indexOf(chosen);
                browser.setSelectedId(updatedIndex >= 0 ? userPresetIdBase + updatedIndex : 0,
                                      juce::dontSendNotification);
                updateModifiedState();
            } else {
                const auto prevIndex = userPresetNames.indexOf(activeUserPresetName);
                browser.setSelectedId(lastProgram == userPresetSentinel && prevIndex >= 0
                                          ? userPresetIdBase + prevIndex
                                          : (processor.isFactoryPresetApplied() ? processor.getCurrentProgram() + 1 : 0),
                                      juce::dontSendNotification);
            }
        }
        return;
    }
    const auto index = selectedId - 1;
    if (index >= 0 && index < processor.getNumPrograms() && index != lastProgram) {
        const auto wasUserOwned = (lastProgram == userPresetSentinel);
        lastProgram = index;
        activeUserPresetName.clear();
        processor.setCurrentProgram(index);
        captureSnapshotFromFactory(index);
        if (wasUserOwned || deleteItemPresent) {
            buildBrowser();
            browser.setSelectedId(index + 1, juce::dontSendNotification);
        }
        updateModifiedState();
    }
}

void PresetBrowser::buildBrowser() {
    browser.clear(juce::dontSendNotification);
    browser.addItem("Default (Init)", initPresetId);
    browser.addSeparator();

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
    if (activeUserPresetName.isNotEmpty() && !userPresetNames.contains(activeUserPresetName))
        activeUserPresetName.clear();
    deleteItemPresent = false;
    if (!userPresetNames.isEmpty()) {
        browser.addSectionHeading("USER");
        for (int i = 0; i < userPresetNames.size(); ++i)
            browser.addItem(userPresetNames[i], userPresetIdBase + i);
        if (lastProgram == userPresetSentinel && activeUserPresetName.isNotEmpty()) {
            browser.addSeparator();
            browser.addItem("Delete \"" + activeUserPresetName + "\"...", deleteCurrentPresetId);
            deleteItemPresent = true;
        }
    }
}

void PresetBrowser::refreshSelection() {
    const auto generation = processor.getUserPresetListGeneration();
    if (generation != seenUserPresetGeneration) {
        syncUserPresetListIfNeeded();
        return;
    }
    const auto selectedUser = processor.getSelectedUserPresetName();
    if (selectedUser.isNotEmpty()) {
        if (!userPresetNames.contains(selectedUser)) {
            if (processor.getUserPresetListGeneration() != generation) {
                syncUserPresetListIfNeeded();
                return;
            }
            processor.clearSelectedUserPreset(selectedUser);
            lastProgram = -1;
            activeUserPresetName.clear();
            hasPresetSnapshot = false;
            if (deleteItemPresent)
                buildBrowser();
            if (browser.getSelectedId() != 0)
                browser.setSelectedId(0, juce::dontSendNotification);
            updateModifiedState();
            return;
        }
        if (lastProgram != userPresetSentinel || activeUserPresetName != selectedUser) {
            lastProgram = userPresetSentinel;
            activeUserPresetName = selectedUser;
            const auto userIndex = userPresetNames.indexOf(selectedUser);
            browser.setSelectedId(userIndex >= 0 ? userPresetIdBase + userIndex : 0,
                                  juce::dontSendNotification);
            captureSnapshotFromUser(selectedUser);
        }
        updateModifiedState();
        return;
    }
    if (lastProgram == userPresetSentinel) {
        lastProgram = -1;
        activeUserPresetName.clear();
        if (deleteItemPresent)
            buildBrowser();
    }
    const auto program = processor.getCurrentProgram();
    // Nothing factory-applied yet: show no selection so the first pick applies.
    if (!processor.isFactoryPresetApplied()) {
        lastProgram = -1;
        activeUserPresetName.clear();
        hasPresetSnapshot = false;
        if (deleteItemPresent)
            buildBrowser();
        if (browser.getSelectedId() != 0)
            browser.setSelectedId(0, juce::dontSendNotification);
        updateModifiedState();
        return;
    }
    if (program != lastProgram) {
        lastProgram = program;
        activeUserPresetName.clear();
        if (deleteItemPresent)
            buildBrowser();
        if (program >= 0 && program < presetItemCount) {
            browser.setSelectedId(program + 1, juce::dontSendNotification);
            captureSnapshotFromFactory(program);
        }
    }
    updateModifiedState();
}

void PresetBrowser::syncUserPresetListIfNeeded() {
    if (processor.getUserPresetListGeneration() != seenUserPresetGeneration) {
        seenUserPresetGeneration = processor.getUserPresetListGeneration();
        syncUserPresetList();
    }
}

void PresetBrowser::refreshUserPresetList() {
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
    syncUserPresetList();
}

void PresetBrowser::syncUserPresetList() {
    const auto selectedName = activeUserPresetName.isNotEmpty() ? activeUserPresetName : browser.getText();
    const auto userOwned = lastProgram == userPresetSentinel;
    buildBrowser();
    const auto userIndex = userPresetNames.indexOf(selectedName);
    if (userOwned && userIndex >= 0) {
        activeUserPresetName = selectedName;
        browser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
        captureSnapshotFromUser(selectedName);
    } else {
        lastProgram = -1;
        activeUserPresetName.clear();
        hasPresetSnapshot = false;
    }
    refreshSelection();
}

bool PresetBrowser::saveAs(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    if (!processor.saveUserPreset(trimmed, true))
        return false;
    lastProgram = userPresetSentinel;
    activeUserPresetName = trimmed;
    buildBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
    const auto userIndex = userPresetNames.indexOf(trimmed);
    if (userIndex >= 0)
        browser.setSelectedId(userPresetIdBase + userIndex, juce::dontSendNotification);
    captureSnapshotFromProcessor();
    updateModifiedState();
    return true;
}

void PresetBrowser::stepPreset(int delta) {
    std::vector<StepEntry> entries;
    entries.reserve(static_cast<std::size_t>(presetItemCount + userPresetNames.size()));
    for (int i = 0; i < presetItemCount; ++i)
        entries.push_back({ false, i, {} });
    for (int i = 0; i < userPresetNames.size(); ++i)
        entries.push_back({ true, -1, userPresetNames[i] });
    if (entries.empty())
        return;

    int current = -1;
    if (lastProgram == userPresetSentinel && activeUserPresetName.isNotEmpty()) {
        const auto userIndex = userPresetNames.indexOf(activeUserPresetName);
        if (userIndex >= 0)
            current = presetItemCount + userIndex;
    } else if (processor.isFactoryPresetApplied()) {
        const auto prog = processor.getCurrentProgram();
        if (prog >= 0 && prog < presetItemCount)
            current = prog;
    }

    const auto total = static_cast<int>(entries.size());
    const auto target = current < 0
        ? (delta >= 0 ? 0 : total - 1)
        : (current + delta % total + total) % total;
    const auto& entry = entries[static_cast<std::size_t>(target)];
    if (entry.isUser) {
        if (processor.loadUserPreset(entry.userName)) {
            lastProgram = userPresetSentinel;
            activeUserPresetName = entry.userName;
            captureSnapshotFromUser(entry.userName);
            buildBrowser();
            const auto userIndex = userPresetNames.indexOf(entry.userName);
            browser.setSelectedId(userIndex >= 0 ? userPresetIdBase + userIndex : 0, juce::dontSendNotification);
            updateModifiedState();
        }
    } else {
        const auto wasUserOwned = (lastProgram == userPresetSentinel);
        lastProgram = entry.factoryIndex;
        activeUserPresetName.clear();
        processor.setCurrentProgram(entry.factoryIndex);
        captureSnapshotFromFactory(entry.factoryIndex);
        if (wasUserOwned || deleteItemPresent)
            buildBrowser();
        browser.setSelectedId(entry.factoryIndex + 1, juce::dontSendNotification);
        updateModifiedState();
    }
}

void PresetBrowser::deleteActiveUserPreset() {
    if (activeUserPresetName.isEmpty())
        return;
    if (!processor.deleteUserPreset(activeUserPresetName))
        return;
    activeUserPresetName.clear();
    lastProgram = -1;
    hasPresetSnapshot = false;
    buildBrowser();
    seenUserPresetGeneration = processor.getUserPresetListGeneration();
    browser.setSelectedId(0, juce::dontSendNotification);
    updateModifiedState();
}

void PresetBrowser::promptDeleteCurrent() {
    if (activeUserPresetName.isEmpty())
        return;
    const auto targetName = activeUserPresetName;
    showThemedConfirm("Delete user preset",
                      "Delete user preset \"" + targetName + "\"?",
                      "Delete", "Cancel", deleteDialog,
                      [this, targetName](int confirmed) {
                          if (confirmed != 0 && activeUserPresetName == targetName)
                              deleteActiveUserPreset();
                      });
}

void PresetBrowser::promptSave() {
    dismissDialogs();
    auto* dialog = new juce::AlertWindow("Save user preset",
                                         "Store the current settings as a user preset.",
                                         juce::MessageBoxIconType::NoIcon, &parent);
    dialog->setLookAndFeel(&parent.getLookAndFeel());
    activeSaveDialog = dialog;
    dialog->addTextEditor("presetName", "", "Preset name:");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeSelf = juce::WeakReference<PresetBrowser>(this),
         safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog)](int result) {
            if (safeDialog != nullptr)
                safeDialog->setLookAndFeel(nullptr);
            if (result == 0 || safeSelf == nullptr || safeDialog == nullptr)
                return;
            const auto name = safeDialog->getTextEditorContents("presetName").trim();
            if (name.isEmpty())
                return;
            auto* self = safeSelf.get();
            if (!self->processor.listUserPresets().contains(name)) {
                if (!self->saveAs(name))
                    self->showSaveError();
                return;
            }
            self->showThemedConfirm("Overwrite user preset",
                                    "A user preset named \"" + name + "\" already exists. Overwrite it?",
                                    "Overwrite", "Cancel", self->overwriteDialog,
                                    [self, name](int overwrite) {
                                        if (overwrite != 0 && !self->saveAs(name))
                                            self->showSaveError();
                                    });
        }), true);
}

void PresetBrowser::showSaveError() {
    dismissDialogs();
    auto* dialog = new juce::AlertWindow("Save user preset",
                                         "Could not save the preset file. Check the preset folder and try again.",
                                         juce::MessageBoxIconType::WarningIcon, &parent);
    dialog->setLookAndFeel(&parent.getLookAndFeel());
    dialog->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    activeSaveDialog = dialog;
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeDialog = juce::Component::SafePointer<juce::AlertWindow>(dialog)](int) {
            if (safeDialog != nullptr)
                safeDialog->setLookAndFeel(nullptr);
        }), true);
}

} // namespace yinyeng::ui
