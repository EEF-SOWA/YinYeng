#include "Presets/FactoryPresets.h"

#include <array>

namespace yinyeng::presets {
namespace {
constexpr std::array<FactoryPreset, 24> kPresets {{
    { "Presence",         PresetCategory::vocal,      0.46f, 0.15f,  0.0f, 0.86f, -0.2f, true,  1 },
    { "Body",             PresetCategory::vocal,      0.62f, 0.08f, -0.5f, 0.82f, -0.3f, true,  1 },
    { "Air Without Hype", PresetCategory::vocal,      0.28f, 0.22f,  0.0f, 0.72f, -0.1f, true,  2 },
    { "Intimate",         PresetCategory::vocal,      0.51f, 0.05f, -1.0f, 0.68f,  0.1f, true,  1 },
    { "Lead Forward",     PresetCategory::vocal,      0.50f, 0.21f,  0.5f, 0.84f, -0.5f, true,  2 },
    { "Parallel Glow",    PresetCategory::vocal,      0.73f, 0.17f,  0.0f, 0.54f,  0.0f, true,  1 },
    { "Punch",            PresetCategory::drum,       0.25f, 0.59f,  0.0f, 0.88f, -0.4f, true,  1 },
    { "Snare Crack",      PresetCategory::drum,       0.19f, 0.74f,  0.8f, 0.82f, -0.6f, true,  2 },
    { "Kick Weight",      PresetCategory::drum,       0.54f, 0.21f, -0.8f, 0.69f, -0.2f, true,  1 },
    { "Drum Bus Glue",    PresetCategory::drum,       0.43f, 0.37f,  0.0f, 0.76f, -0.3f, true,  2 },
    { "Room Energy",      PresetCategory::drum,       0.31f, 0.48f,  0.4f, 0.63f, -0.1f, true,  1 },
    { "Parallel Smash",   PresetCategory::drum,       0.78f, 0.66f, -1.2f, 0.47f, -0.4f, true,  2 },
    { "Mix Presence",     PresetCategory::bus,        0.34f, 0.15f,  0.0f, 0.61f, -0.1f, true,  2 },
    { "Gentle Density",   PresetCategory::bus,        0.41f, 0.11f, -0.6f, 0.56f,  0.0f, true,  1 },
    { "Clean Excitement", PresetCategory::bus,        0.18f, 0.39f,  0.2f, 0.52f, -0.2f, true,  2 },
    { "Cohesive Heat",    PresetCategory::bus,        0.55f, 0.28f, -0.4f, 0.64f, -0.3f, true,  1 },
    { "Bass Definition",  PresetCategory::instrument, 0.49f, 0.12f, -1.0f, 0.58f, -0.1f, true,  1 },
    { "Guitar Forward",   PresetCategory::instrument, 0.52f, 0.24f,  0.0f, 0.74f, -0.2f, true,  2 },
    { "Keys Shine",       PresetCategory::instrument, 0.23f, 0.44f,  0.3f, 0.67f, -0.3f, true,  2 },
    { "Synth Weight",     PresetCategory::instrument, 0.66f, 0.31f, -0.7f, 0.71f, -0.4f, true,  1 },
    { "Odd Ritual",       PresetCategory::creative,   0.91f, 0.06f,  0.0f, 0.83f, -0.8f, true,  2 },
    { "Even Bloom",       PresetCategory::creative,   0.12f, 0.89f,  0.0f, 0.80f, -0.7f, true,  2 },
    { "Black & White",    PresetCategory::creative,   0.82f, 0.77f, -1.5f, 0.62f, -0.9f, true,  2 },
    { "Extreme Parallel", PresetCategory::creative,   1.00f, 0.94f, -2.0f, 0.62f, -1.5f, true,  2 },
}};
}

std::span<const FactoryPreset> all() noexcept {
    return kPresets;
}

} // namespace yinyeng::presets
