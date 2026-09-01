#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_graphics/juce_graphics.h>

#include <iostream>
#include <memory>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI initialiseGui;
    const auto output = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                                 : juce::File::getCurrentWorkingDirectory().getChildFile("yinyeng-ui.png");
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->setRateAndBufferSizeDetails(48000.0, 512);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    if (editor == nullptr) {
        std::cerr << "Editor creation failed\n";
        return 1;
    }
    editor->resized();
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
    output.deleteFile();
    juce::FileOutputStream stream(output);
    if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream)) {
        std::cerr << "Could not write UI image\n";
        return 1;
    }
    std::cout << output.getFullPathName() << '\n';
    editor.reset();
    processor->releaseResources();
    return 0;
}
