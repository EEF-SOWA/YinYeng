#pragma once

#include <JuceHeader.h>

#include <array>
#include <cstdint>
#include <functional>

class YinYengAudioProcessor;

namespace yinyeng::ui {

// Owns the editor's preset browser state: list rebuilding, user/factory recall,
// stepping, init reset, modified tracking, host sync and save/delete dialogs.
class PresetBrowser final {
public:
    PresetBrowser(YinYengAudioProcessor&, juce::Component& parent, juce::ComboBox& browser,
                  juce::TextButton& saveButton, juce::TextButton& prevButton, juce::TextButton& nextButton);
    ~PresetBrowser();

    // Populates the browser and records the current user-preset generation.
    void initialise();
    // Installs the combo box, step and save button callbacks.
    void connect();
    // Rebuilds the user list if the processor's user preset list changed.
    void syncUserPresetListIfNeeded();
    // Rescans disk when the menu opens, so presets saved by another instance appear.
    void refreshUserPresetList();
    // Keeps the browser on the host's factory program unless a user preset owns it.
    void refreshSelection();
    bool saveAs(const juce::String& name);
    void stepPreset(int delta);
    void deleteActiveUserPreset();
    bool isModified() const noexcept { return presetModified; }

private:
    void buildBrowser();
    void onSelectionChanged();
    void syncUserPresetList();
    void promptSave();
    void showSaveError();
    void promptDeleteCurrent();
    void captureSnapshotFromProcessor();
    void captureSnapshotFromFactory(int index);
    void captureSnapshotFromUser(const juce::String& name);
    void updateModifiedState();
    void dismissDialogs();
    void showThemedConfirm(const juce::String& title, const juce::String& message,
                           const juce::String& okText, const juce::String& cancelText,
                           juce::Component::SafePointer<juce::AlertWindow>& slot,
                           std::function<void(int)> callback);

    YinYengAudioProcessor& processor;
    juce::Component& parent;
    juce::ComboBox& browser;
    juce::TextButton& saveButton;
    juce::TextButton& prevButton;
    juce::TextButton& nextButton;
    juce::StringArray userPresetNames;
    juce::String activeUserPresetName;
    int presetItemCount = 0;
    // Program the browser is showing, or userPresetSentinel while a user
    // preset is the selected entry. The refresh timer only syncs the browser
    // when this no longer matches the processor's factory index.
    int lastProgram = -1;
    // Lets the timer notice a state restore or save that changed the user list.
    std::uint32_t seenUserPresetGeneration = 0;
    std::array<float, 11> presetSnapshot {};
    bool hasPresetSnapshot = false;
    bool presetModified = false;
    bool deleteItemPresent = false;
    juce::Component::SafePointer<juce::AlertWindow> activeSaveDialog;
    juce::Component::SafePointer<juce::AlertWindow> overwriteDialog;
    juce::Component::SafePointer<juce::AlertWindow> deleteDialog;
    static constexpr int initPresetId = 900;
    static constexpr int userPresetSentinel = -2;
    static constexpr int userPresetIdBase = 1000;
    static constexpr int deleteCurrentPresetId = 100000;

    JUCE_DECLARE_WEAK_REFERENCEABLE(PresetBrowser)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBrowser)
};

} // namespace yinyeng::ui
