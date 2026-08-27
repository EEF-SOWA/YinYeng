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
}

int main() {
    testExactPublicHostParameterIds();
    std::cout << "PASS: exact public host parameter IDs\n";
    return EXIT_SUCCESS;
}
