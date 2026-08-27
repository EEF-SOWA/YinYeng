#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void testExactPublicHostParameterIds() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    const std::vector<juce::String> expected {
        "yin", "yang", "input", "mix", "output", "autoGain", "quality", "bypass"
    };
    const auto& actual = processor->getParameters();

    require(static_cast<std::size_t>(actual.size()) == expected.size(), "host parameter count changed");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(actual[index]);
        require(ranged != nullptr, "host parameter is not ranged");
        require(ranged->getParameterID() == expected[index], "host parameter ID or order changed");
    }
}

juce::RangedAudioParameter& parameterWithId(juce::AudioProcessor& processor, const juce::String& id) {
    for (auto* parameter : processor.getParameters()) {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            ranged != nullptr && ranged->getParameterID() == id) {
            return *ranged;
        }
    }

    std::cerr << "FAIL: missing host parameter " << id << '\n';
    std::exit(EXIT_FAILURE);
}

void testForeignStateIsRejected() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto& yin = parameterWithId(*processor, "yin");
    yin.setValueNotifyingHost(yin.convertTo0to1(0.75f));
    const auto expectedYin = yin.convertFrom0to1(yin.getValue());

    juce::XmlElement foreignState("FOREIGN_PARAMETERS");
    juce::MemoryBlock foreignData;
    juce::AudioPluginInstance::copyXmlToBinary(foreignState, foreignData);
    processor->setStateInformation(foreignData.getData(), static_cast<int>(foreignData.getSize()));

    juce::MemoryBlock restoredData;
    processor->getStateInformation(restoredData);
    const auto restoredState = juce::AudioPluginInstance::getXmlFromBinary(
        restoredData.getData(), static_cast<int>(restoredData.getSize()));

    require(restoredState != nullptr, "state restore produced no XML");
    require(restoredState->hasTagName("PARAMETERS"), "foreign state root replaced APVTS state");
    require(yin.convertFrom0to1(yin.getValue()) == expectedYin, "foreign state changed current parameter");
}
}

int main() {
    testExactPublicHostParameterIds();
    testForeignStateIsRejected();
    std::cout << "PASS: plugin public contract\n";
    return EXIT_SUCCESS;
}
