#pragma once

#include <span>

namespace yinyeng::presets {

enum class PresetCategory { vocal, drum, bus, instrument, creative };

struct FactoryPreset {
    const char* name;
    PresetCategory category;
    float yin;
    float yang;
    float inputDb;
    float mix;
    float outputDb;
    bool autoGain;
    int quality;
};

std::span<const FactoryPreset> all() noexcept;

} // namespace yinyeng::presets
