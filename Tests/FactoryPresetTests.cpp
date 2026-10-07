#include "Presets/FactoryPresets.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void testFactoryBankContract() {
    const auto presets = yinyeng::presets::all();
    require(presets.size() == 24, "factory bank must contain 24 presets");

    std::array<int, 5> categoryCounts {};
    std::set<std::string> names;
    std::set<std::string> valueTuples;
    for (const auto& preset : presets) {
        require(preset.name != nullptr && *preset.name != '\0', "factory preset has no name");
        names.emplace(preset.name);
        ++categoryCounts[static_cast<std::size_t>(preset.category)];
        require(std::isfinite(preset.yin) && preset.yin >= 0.0f && preset.yin <= 1.0f,
                "factory Yin is outside its range");
        require(std::isfinite(preset.yang) && preset.yang >= 0.0f && preset.yang <= 1.0f,
                "factory Yang is outside its range");
        require(std::isfinite(preset.inputDb) && preset.inputDb >= -24.0f && preset.inputDb <= 24.0f,
                "factory input trim is outside its range");
        require(std::isfinite(preset.mix) && preset.mix >= 0.0f && preset.mix <= 1.0f,
                "factory mix is outside its range");
        require(std::isfinite(preset.outputDb) && preset.outputDb >= -24.0f && preset.outputDb <= 24.0f,
                "factory output trim is outside its range");
        require(preset.quality >= 0 && preset.quality <= 2, "factory quality is outside its range");
        valueTuples.emplace(std::to_string(preset.yin) + ":" + std::to_string(preset.yang) + ":"
                            + std::to_string(preset.inputDb) + ":" + std::to_string(preset.mix) + ":"
                            + std::to_string(preset.outputDb) + ":" + std::to_string(preset.autoGain)
                            + ":" + std::to_string(preset.quality));
    }
    require(names.size() == presets.size(), "factory preset names are not unique");
    require(valueTuples.size() == presets.size(), "factory preset values are not unique");
    require(categoryCounts == std::array<int, 5> { 6, 6, 4, 4, 4 },
            "factory preset category coverage changed");
}
}

int main() {
    testFactoryBankContract();
    std::cout << "PASS: factory preset contract\\n";
    return EXIT_SUCCESS;
}
