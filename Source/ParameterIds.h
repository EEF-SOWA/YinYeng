#pragma once

#include <array>

namespace yinyeng::params {

inline constexpr const char* kYin = "yin";
inline constexpr const char* kYang = "yang";
inline constexpr const char* kInput = "input";
inline constexpr const char* kMix = "mix";
inline constexpr const char* kOutput = "output";
inline constexpr const char* kAutoGain = "autoGain";
inline constexpr const char* kQuality = "quality";
inline constexpr const char* kAnalogFinish = "analogFinish";
inline constexpr const char* kBypass = "bypass";
inline constexpr const char* kLink = "link";
inline constexpr const char* kPunish = "punish";

inline constexpr std::array<const char*, 11> kAll {
    kYin, kYang, kInput, kMix, kOutput, kAutoGain, kQuality, kAnalogFinish, kBypass, kLink, kPunish
};

} // namespace yinyeng::params
