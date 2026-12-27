#pragma once

// The only spacings, radii, text sizes and fixed control sizes the editor uses.
namespace yinyeng::ui::tokens {
inline constexpr int space4 = 4;
inline constexpr int space8 = 8;
inline constexpr int space12 = 12;
inline constexpr int space16 = 16;
inline constexpr int space24 = 24;
inline constexpr int space32 = 32;

inline constexpr float radiusSmall = 4.0f;
inline constexpr float radiusMedium = 8.0f;
inline constexpr float radiusLarge = 12.0f;

inline constexpr float focusOutline = 2.0f;

inline constexpr float textCaption = 11.0f;
inline constexpr float textBody = 13.0f;
inline constexpr float textValue = 20.0f;
inline constexpr float textTitle = 24.0f;
inline constexpr float textWordmark = 30.0f;

inline constexpr int headerHeight = 58;
inline constexpr int stripHeight = 96;
inline constexpr int controlHeight = 32;
inline constexpr int captionHeight = 14;
inline constexpr int trimReadoutHeight = 18;
inline constexpr int macroReadoutWidth = 120;
inline constexpr int macroReadoutHeight = 26;

inline constexpr int wordmarkWidth = 274;
inline constexpr int selectorsMaxWidth = 440;
inline constexpr int skinWidth = 132;
inline constexpr int saveWidth = 52;
inline constexpr int toggleMinWidth = 112;
inline constexpr int toggleMaxWidth = 148;

inline constexpr int macroMinSide = 120;
inline constexpr int macroTitleHeight = 30;
inline constexpr int macroFootHeight = 24;
inline constexpr int balanceValueHeight = 24;
inline constexpr int levelReadoutHeight = 16;
inline constexpr int meterWidth = 16;
inline constexpr int meterScaleWidth = 24;

// Shares of the window, stage or gauge that keep the composition at every size.
inline constexpr int togglePermille = 145;
inline constexpr int centreColumnPermille = 366;
inline constexpr int macroPercent = 74;
inline constexpr int fieldOverhangPercent = 8;
inline constexpr float fieldHeightRatio = 1.16f; // the stage plus the overhang on both sides
inline constexpr float emblemRim = 0.06f;
} // namespace yinyeng::ui::tokens
