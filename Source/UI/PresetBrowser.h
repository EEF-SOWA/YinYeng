#pragma once

#include <JuceHeader.h>

#include <cstdint>

class YinYengAudioProcessor;

namespace yinyeng::ui {

// Owns the editor's preset browser state: list rebuilding, user/factory recall,
// host program synchronisation and the save/overwrite dialog. The editor owns
// the combo box and save button and forwards their events here.
class PresetBrowser final {
public:
    PresetBrowser(YinYengAudioProcessor&, juce::Component& parent, juce::ComboBox& browser,
                  juce::TextButton& saveButton);
    ~PresetBrowser();

    // Populates the browser and records the current user-preset generation.
    void initialise();
    // Installs the combo box and save button callbacks.
    void connect();
    // Rebuilds the user list if the processor's user preset list changed.
    void syncUserPresetListIfNeeded();
    // Keeps the browser on the host's factory program unless a user preset owns it.
    void refreshSelection();
    void saveAs(const juce::String& name);

private:
    void buildBrowser();
    void onSelectionChanged();
    void syncUserPresetList();
    void promptSave();

    YinYengAudioProcessor& processor;
    juce::Component& parent;
    juce::ComboBox& browser;
    juce::TextButton& saveButton;
    juce::StringArray userPresetNames;
    int presetItemCount = 0;
    // Program the browser is showing, or userPresetSentinel while a user
    // preset is the selected entry. The refresh timer only syncs the browser
    // when this no longer matches the processor's factory index.
    int lastProgram = -1;
    // Lets the timer notice a state restore or save that changed the user list.
    std::uint32_t seenUserPresetGeneration = 0;
    // Factory recall generation captured when a user preset took over the browser.
    std::uint32_t sentinelFactoryGeneration = 0;
    juce::Component::SafePointer<juce::AlertWindow> activeSaveDialog;
    juce::ScopedMessageBox overwriteDialog;
    static constexpr int userPresetSentinel = -2;
    static constexpr int userPresetIdBase = 1000;

    JUCE_DECLARE_WEAK_REFERENCEABLE(PresetBrowser)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBrowser)
};

} // namespace yinyeng::ui
