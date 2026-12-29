#pragma once

// The only spacings, radii, text sizes and fixed control sizes the editor uses.
namespace yinyeng::ui::tokens {
inline constexpr int space4 = 4;
inline constexpr int labelGap = 6;
inline constexpr int space8 = 8;
inline constexpr int space12 = 12;
inline constexpr int space16 = 16;
inline constexpr int space24 = 24;
inline constexpr int space32 = 32;

inline constexpr float radiusSmall = 4.0f;
inline constexpr float radiusMedium = 6.0f;

inline constexpr float focusOutline = 2.0f;

inline constexpr float textCaption = 11.0f;
inline constexpr float textBody = 13.0f;
inline constexpr float textValue = 20.0f;
inline constexpr float textWordmark = 22.0f;

inline constexpr int headerHeight = 50;
inline constexpr int stripHeight = 96;
inline constexpr int controlHeight = 32;
inline constexpr int captionHeight = 14;
inline constexpr int trimReadoutHeight = 18;
inline constexpr int levelReadoutHeight = 16;
inline constexpr int macroReadoutWidth = 108;
inline constexpr int macroReadoutHeight = 26;

inline constexpr int wordmarkWidth = 204;
inline constexpr int selectorsMaxWidth = 540;
inline constexpr int qualityWidth = 116;
inline constexpr int saveWidth = 60;
inline constexpr int bypassWidth = 104;
inline constexpr int matchWidth = 116;
inline constexpr int matchWellHeight = 36;

inline constexpr int macroMinSide = 120;
inline constexpr int macroMaxSide = 260;
inline constexpr int macroTitleHeight = 22;
inline constexpr int macroFootHeight = 18;
inline constexpr int balanceEmblemMin = 64;
inline constexpr int balanceEmblemMax = 96;
inline constexpr int balanceValueHeight = 24;
inline constexpr int meterWidth = 14;
inline constexpr int meterScaleWidth = 24;
inline constexpr int balanceBarHeight = 6;

// Shares of the window or stage that keep the composition at every size.
inline constexpr int centreColumnPermille = 300;
inline constexpr int macroPercent = 78;
inline constexpr int trimsPercent = 38;
} // namespace yinyeng::ui::tokens
