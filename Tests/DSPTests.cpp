#include "DSP/YinYengDSP.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool finiteAndClose(float value, float expected) {
    return std::isfinite(value) && std::abs(value - expected) <= 1.0e-6f;
}

void testTwoMacroParameterContract() {
    yinyeng::Processor processor;
    yinyeng::Parameters requested;
    requested.yin = 0.75f;
    requested.yang = 0.60f;
    requested.inputDb = -3.0f;
    requested.mix = 0.80f;
    requested.outputDb = 1.0f;
    requested.autoGain = true;
    requested.bypass = false;

    processor.setParameters(requested);
    const auto& actual = processor.getParameters();
    require(actual.yin == 0.75f, "Yin contract value was not preserved exactly");
    require(actual.yang == 0.60f, "Yang contract value was not preserved exactly");
    require(actual.inputDb == -3.0f, "Input trim contract value was not preserved exactly");
    require(actual.mix == 0.80f, "Mix contract value was not preserved exactly");
    require(actual.outputDb == 1.0f, "Output trim contract value was not preserved exactly");
    require(actual.autoGain, "Auto gain contract value was not preserved");
    require(!actual.bypass, "Bypass contract value was not preserved");
}

void testParameterNormalization() {
    yinyeng::Processor processor;
    yinyeng::Parameters invalid;
    invalid.yin = std::numeric_limits<float>::quiet_NaN();
    invalid.yang = -1.0f;
    invalid.inputDb = std::numeric_limits<float>::infinity();
    invalid.mix = 2.0f;
    invalid.outputDb = -100.0f;
    processor.setParameters(invalid);

    const auto& actual = processor.getParameters();
    require(finiteAndClose(actual.yin, 0.0f) && finiteAndClose(actual.yang, 0.0f),
            "macro normalization failed");
    require(finiteAndClose(actual.inputDb, 0.0f) && finiteAndClose(actual.outputDb, -24.0f),
            "trim normalization failed");
    require(finiteAndClose(actual.mix, 1.0f), "mix normalization failed");
}

void testFiniteExtremeSamplesDoNotOverflow() {
    yinyeng::Processor processor;
    yinyeng::Parameters parameters;
    parameters.yin = 1.0f;
    parameters.yang = 1.0f;
    parameters.inputDb = 24.0f;
    parameters.mix = 0.5f;
    parameters.outputDb = 24.0f;
    processor.setParameters(parameters);

    std::array<float, 2> left { std::numeric_limits<float>::max(), -std::numeric_limits<float>::max() };
    auto right = left;
    processor.processStereo(left.data(), right.data(), left.size());
    for (std::size_t index = 0; index < left.size(); ++index)
        require(std::isfinite(left[index]) && std::isfinite(right[index]),
                "finite extreme sample produced non-finite output");
}
}

int main() {
    testTwoMacroParameterContract();
    testParameterNormalization();
    testFiniteExtremeSamplesDoNotOverflow();
    std::cout << "PASS: two-macro DSP parameter contract and normalization\n";
    return EXIT_SUCCESS;
}
