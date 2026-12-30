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

struct Metrics {
    float caption, button, body, title, value, trim, scale, match, wordmark;
    int margin, headerHeight, stripHeight, controlHeight, macroReadoutHeight, meterWidth, centreColumnMax;
    int wordmarkWidth, macroMaxSide, captionHeight, trimReadoutHeight, levelReadoutHeight;
    int qualityWidth, iconButtonWidth, saveWidth, abWidth, bypassWidth, headerGap;
};

inline constexpr Metrics small  { 12.5f, 13, 14, 16, 22, 14, 12, 15, 20,
                                  16, 54, 104, 34, 30, 18, 280, 192, 248, 16, 20, 18,
                                  84, 32, 48, 40, 80, 6 };
inline constexpr Metrics medium { 13.5f, 14, 15, 18, 24, 15, 13, 16, 22,
                                  24, 58, 112, 36, 34, 20, 320, 212, 268, 18, 22, 20,
                                  98, 34, 58, 46, 94, 8 };
inline constexpr Metrics large  { 14.5f, 15, 16, 20, 26, 16, 14, 17, 24,
                                  28, 62, 120, 40, 38, 22, 360, 232, 288, 18, 24, 22,
                                  108, 38, 64, 52, 102, 12 };

inline constexpr int macroMinSide = 164;
inline constexpr int macroTitleHeight = 26;
inline constexpr int macroFootHeight = 20;

inline constexpr int sealWidth = 18;
inline constexpr int sealHeight = 20;
inline constexpr int taijiMark = 22;

// Centre column: harmonic preview tier above, adjacent IN/OUT level bridge below.
inline constexpr int centreColumnMin = 268; // 820 px stage: leaves a 218 px macro well per side
inline constexpr int centreColumnPermille = 325;
inline constexpr int previewMinHeight = 112;
inline constexpr int previewMaxHeight = 184;
inline constexpr int previewHeightPercent = 36;
inline constexpr int balanceEmblemSize = 28;
inline constexpr int linkMinWidth = 76;
inline constexpr int linkMaxWidth = 92;
inline constexpr int meterScaleWidth = 52;

// Bottom strip: trims left, character toggles middle, AUTO GAIN + MATCH right.
inline constexpr int toggleMinWidth = 92;
inline constexpr int toggleMaxWidth = 118;
inline constexpr int matchWidth = 212; // AUTO GAIN (104) + 8 + MATCH well (100)
} // namespace yinyeng::ui::tokens
