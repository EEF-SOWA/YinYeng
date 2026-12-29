#pragma once

// The only spacings, radii, text sizes and fixed control sizes the editor uses.
namespace yinyeng::ui::tokens {
inline constexpr int space4 = 4;
inline constexpr int labelGap = 6; // captions only
inline constexpr int space8 = 8;
inline constexpr int space12 = 12;
inline constexpr int space16 = 16;
inline constexpr int space24 = 24;
inline constexpr int space32 = 32;

inline constexpr float radiusSmall = 4.0f;
inline constexpr float radiusMedium = 6.0f;

inline constexpr float focusOutline = 2.0f;

// Five steps, all key text >= 10.5 px.
inline constexpr float textCaption = 11.0f;
inline constexpr float textLabel = 12.5f;
inline constexpr float textBody = 13.5f;
inline constexpr float textValue = 18.0f;
inline constexpr float textWordmark = 22.0f;

inline constexpr int headerHeight = 50;
inline constexpr int stripHeight = 96;
inline constexpr int controlHeight = 32;
inline constexpr int captionHeight = 14;
inline constexpr int trimReadoutHeight = 18;
inline constexpr int levelReadoutHeight = 16;
inline constexpr int macroReadoutHeight = 26;

inline constexpr int wordmarkWidth = 232;
inline constexpr int qualityWidth = 114;
inline constexpr int saveWidth = 60;
inline constexpr int bypassWidth = 100;

inline constexpr int macroMinSide = 164;
inline constexpr int macroMaxSide = 248;
inline constexpr int macroTitleHeight = 22;
inline constexpr int macroFootHeight = 16;

inline constexpr int sealWidth = 18;
inline constexpr int sealHeight = 20;
inline constexpr int taijiMark = 22;

// Centre column: harmonic preview tier above, adjacent IN/OUT level bridge below.
inline constexpr int centreColumnMin = 268; // 820 px stage: leaves a 218 px macro well per side
inline constexpr int centreColumnMax = 320;
inline constexpr int centreColumnPermille = 300;
inline constexpr int previewMinHeight = 112;
inline constexpr int previewMaxHeight = 184;
inline constexpr int previewHeightPercent = 36;
inline constexpr int balanceEmblemSize = 28;
inline constexpr int linkMinWidth = 76;
inline constexpr int linkMaxWidth = 92;
inline constexpr int meterWidth = 16;
inline constexpr int meterScaleWidth = 52;

// Bottom strip: trims left, character toggles middle, AUTO GAIN + MATCH right.
inline constexpr int toggleMinWidth = 92;
inline constexpr int toggleMaxWidth = 118;
inline constexpr int matchWidth = 204; // AUTO GAIN (104) + 8 + MATCH well (92)
} // namespace yinyeng::ui::tokens
