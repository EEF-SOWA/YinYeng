#include "Drawing.h"

namespace yinyeng::ui {
YinYengPalette paletteFor(YinYengLookAndFeel::Skin skin) {
    switch (skin) {
        case YinYengLookAndFeel::Skin::kilnPaper:
            // Sumi ink stays dark on a light paper backdrop, so the taiji keeps its contrast.
            return {
                .ink = juce::Colour(0xff1a1613),
                .slate = juce::Colour(0xffece5d8),
                .porcelain = juce::Colour(0xff1a1613),
                .muted = juce::Colour(0xff52483e),
                .yinTint = juce::Colour(0xff185894),
                .yangTint = juce::Colour(0xffae1a1a),
                .yangPaper = juce::Colour(0xfffbf8f2),
                .hairline = juce::Colour(0x28261e16),
                .vermilion = juce::Colour(0xffd92b1e),
                .antiqueGold = juce::Colour(0xff87662a),
                .yinTrack = juce::Colour(0xff8ea5bb),
                .yangTrack = juce::Colour(0xffdab3a8),
                .yinPanelTop = juce::Colour(0xff2e2a26),
                .yinPanelBottom = juce::Colour(0xff181614),
                .toggleLampOff = juce::Colour(0xff9c9080),
                .backdropBottom = juce::Colour(0xffd2c8b6),
            };
        case YinYengLookAndFeel::Skin::cryoMagma:
            // Gunmetal: ice cyan yin against vacuum-tube copper yang.
            return {
                .ink = juce::Colour(0xff090d12),
                .slate = juce::Colour(0xff161f28),
                .porcelain = juce::Colour(0xffebf3f7),
                .muted = juce::Colour(0xff7e93a3),
                .yinTint = juce::Colour(0xff33d4f5),
                .yangTint = juce::Colour(0xffff762e),
                .yangPaper = juce::Colour(0xfff5e5d6),
                .hairline = juce::Colour(0x24b8e4ff),
                .vermilion = juce::Colour(0xffff334b),
                .antiqueGold = juce::Colour(0xff8ca2b3),
                .yinTrack = juce::Colour(0xff103340),
                .yangTrack = juce::Colour(0xff3d2112),
                .yinPanelTop = juce::Colour(0xff1f2a36),
                .yinPanelBottom = juce::Colour(0xff10161d),
                .toggleLampOff = juce::Colour(0xff364452),
                .backdropBottom = juce::Colour(0xff090d12),
            };
        case YinYengLookAndFeel::Skin::lacquer:
            // Oxblood lacquer: celadon jade yin against saffron gold yang.
            return {
                .ink = juce::Colour(0xff14070a),
                .slate = juce::Colour(0xff2b1016),
                .porcelain = juce::Colour(0xfff7efea),
                .muted = juce::Colour(0xffa8898e),
                .yinTint = juce::Colour(0xff3dd6a8),
                .yangTint = juce::Colour(0xfff5ae35),
                .yangPaper = juce::Colour(0xfff5ebd6),
                .hairline = juce::Colour(0x28ffd4dc),
                .vermilion = juce::Colour(0xffff382e),
                .antiqueGold = juce::Colour(0xffc99b52),
                .yinTrack = juce::Colour(0xff12382d),
                .yangTrack = juce::Colour(0xff422b10),
                .yinPanelTop = juce::Colour(0xff2e151b),
                .yinPanelBottom = juce::Colour(0xff17090c),
                .toggleLampOff = juce::Colour(0xff4f2830),
                .backdropBottom = juce::Colour(0xff14070a),
            };
        case YinYengLookAndFeel::Skin::yinYang:
        default:
            // Ink and paper: yin is cold moonlit silver, yang is warm sunlit gold.
            return {
                .ink = juce::Colour(0xff050506),
                .slate = juce::Colour(0xff141417),
                .porcelain = juce::Colour(0xfff7f1e3),
                .muted = juce::Colour(0xffa39c8d),
                .yinTint = juce::Colour(0xff5aa6f5),
                .yangTint = juce::Colour(0xfff7b82b),
                .yangPaper = juce::Colour(0xfff8e7b8),
                .hairline = juce::Colour(0x22ffffff),
                .vermilion = juce::Colour(0xffd13b2e),
                .antiqueGold = juce::Colour(0xffdba53c),
                .yinTrack = juce::Colour(0xff1b2c44),
                .yangTrack = juce::Colour(0xff7d5c14),
                .yinPanelTop = juce::Colour(0xff17171b),
                .yinPanelBottom = juce::Colour(0xff08080a),
                .toggleLampOff = juce::Colour(0xff55524b),
                .backdropBottom = juce::Colour(0xff050506),
            };
    }
}
} // namespace yinyeng::ui
