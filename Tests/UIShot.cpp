#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_graphics/juce_graphics.h>

#include <array>
#include <iostream>
#include <memory>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {
struct Shot {
    const char* suffix;
    int width;
    int height;
    float scale = 1.0f;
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

bool renderShot(juce::AudioProcessor& processor, const juce::File& directory,
                const juce::String& stem, const Shot& shot, int skinId = 1) {
    const auto deleteEditor = [&processor](juce::AudioProcessorEditor* editor) {
        processor.editorBeingDeleted(editor);
        delete editor;
    };
    std::unique_ptr<juce::AudioProcessorEditor, decltype(deleteEditor)> editor(
        processor.createEditorAndMakeActive(), deleteEditor);
    if (editor == nullptr) {
        std::cerr << "Editor creation failed\n";
        return false;
    }
    editor->setSize(shot.width, shot.height);
    editor->resized();
    auto* skin = dynamic_cast<juce::ComboBox*>(findByIdRecursive(*editor, "skinSelector"));
    if (skin == nullptr) {
        std::cerr << "Skin selector is missing\n";
        return false;
    }
    skin->setSelectedId(skinId, juce::sendNotificationSync);
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, shot.scale);
    const auto output = directory.getChildFile(stem + "-" + shot.suffix + ".png");
    output.deleteFile();
    juce::FileOutputStream stream(output);
    if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream)) {
        std::cerr << "Could not write " << output.getFullPathName() << '\n';
        return false;
    }
    std::cout << output.getFullPathName() << '\n';
    editor.reset();
    return true;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    const auto directory = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                                    : juce::File::getCurrentWorkingDirectory();
    directory.createDirectory();

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setRateAndBufferSizeDetails(48000.0, 512);
    processor->prepareToPlay(48000.0, 512);

    const std::array<Shot, 4> shots { Shot { "min", 820, 560 },
                                      Shot { "default", 820, 560 },
                                      Shot { "max", 1180, 760 },
                                      Shot { "150pct", 820, 560, 1.5f } };
    for (const auto& shot : shots)
        if (!renderShot(*processor, directory, "yinyeng-ui", shot))
            return 1;

    const std::array<const char*, 4> skinNames { "kilnpaper", "yinyang", "cryomagma", "lacquer" };
    for (std::size_t index = 0; index < skinNames.size(); ++index)
        if (!renderShot(*processor, directory, juce::String("yinyeng-skin-") + skinNames[index],
                        Shot { "default", 820, 560 }, static_cast<int>(index) + 1))
            return 1;

    // The README image: a factory preset, so the macros and the balance gauge show a working state.
    processor->setCurrentProgram(1);
    if (!renderShot(*processor, directory, "yinyeng-ui", Shot { "preset", 820, 560 }))
        return 1;

    processor->releaseResources();
    return 0;
}
