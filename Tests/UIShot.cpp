#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_graphics/juce_graphics.h>

#include <array>
#include <cstdlib>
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

bool renderShot(juce::AudioProcessor& processor, const juce::File& directory,
                const juce::String& stem, const Shot& shot) {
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
#ifdef _WIN32
    _putenv_s("YINYENG_USER_PRESET_DIR", "none");
#else
    setenv("YINYENG_USER_PRESET_DIR", "none", 1);
#endif
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    const auto directory = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                                    : juce::File::getCurrentWorkingDirectory();
    directory.createDirectory();

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setRateAndBufferSizeDetails(48000.0, 512);
    processor->prepareToPlay(48000.0, 512);

    const std::array<Shot, 5> shots { Shot { "default", 820, 560 },
                                      Shot { "medium", 980, 640 },
                                      Shot { "200pct", 820, 560, 2.0f },
                                      Shot { "max", 1180, 760 },
                                      Shot { "150pct", 820, 560, 1.5f } };
    for (const auto& shot : shots)
        if (!renderShot(*processor, directory, "yinyeng-ui", shot))
            return 1;

    // The README image: a factory preset, so the macros and the balance gauge show a working state.
    processor->setCurrentProgram(1);
    if (!renderShot(*processor, directory, "yinyeng-ui", Shot { "preset", 820, 560 }))
        return 1;

    for (auto* parameter : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            ranged != nullptr && ranged->getParameterID() == "bypass")
            ranged->setValueNotifyingHost(1.0f);
    if (!renderShot(*processor, directory, "yinyeng-ui", Shot { "bypass", 820, 560 }))
        return 1;

    processor->releaseResources();
    return 0;
}
