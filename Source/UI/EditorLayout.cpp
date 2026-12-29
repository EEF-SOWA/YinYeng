#include "EditorLayout.h"
#include "Tokens.h"

namespace yinyeng::ui {

using namespace tokens;

EditorLayout EditorLayout::compute(juce::Rectangle<int> localBounds) {
    EditorLayout layout;
    layout.bounds = localBounds;
    auto content = localBounds.reduced(space24);

    layout.headerArea = content.removeFromTop(headerHeight);
    content.removeFromTop(space16);
    layout.stripArea = content.removeFromBottom(stripHeight);
    // The taiji field overhangs the stage, so this gap keeps it off the strip.
    content.removeFromBottom(content.getHeight() * fieldOverhangPercent / 100);
    layout.stageArea = content;

    // One width for every toggle in the editor, and for QUALITY beside them in the header.
    const auto toggleWidth = juce::jlimit(toggleMinWidth, toggleMaxWidth,
                                          layout.headerArea.getWidth() * togglePermille / 1000);

    {
        // Title on the left; quality, preset and editor-only skin selectors on the right.
        auto header = layout.headerArea;
        auto controlsArea = header.removeFromRight(
            juce::jmin(selectorsMaxWidth, header.getWidth() - wordmarkWidth - toggleWidth - space12));
        auto skinArea = controlsArea.removeFromRight(skinWidth);
        controlsArea.removeFromRight(space8);
        // High and slim enough to clear the taiji field, whose top reaches the header on tall windows.
        const auto selectorY = layout.headerArea.getY();
        const auto captionY = selectorY - space4 - captionHeight;
        auto presetArea = controlsArea.withY(selectorY).withHeight(controlHeight);
        layout.savePreset = presetArea.removeFromRight(saveWidth);
        presetArea.removeFromRight(space8);
        layout.presetBrowser = presetArea;
        layout.skinSelector = skinArea.withY(selectorY).withHeight(controlHeight);
        layout.captions.push_back({ "PRESET", { controlsArea.getX(), captionY, controlsArea.getWidth(), captionHeight }, textCaption, false });
        layout.captions.push_back({ "SKIN", { skinArea.getX(), captionY, skinArea.getWidth(), captionHeight }, textCaption, false });
        layout.quality = { controlsArea.getX() - space12 - toggleWidth, selectorY, toggleWidth, controlHeight };
        layout.captions.push_back({ "QUALITY", { layout.quality.getX(), captionY, layout.quality.getWidth(), captionHeight }, textCaption, false });
    }

    {
        // The balance emblem is the hero, flanked by the meters and then the two macros.
        const auto columnWidth = localBounds.getWidth() * centreColumnPermille / 1000;
        const auto captionSpan = macroTitleHeight + space4 + macroFootHeight;
        const auto usable = layout.stageArea.getWidth() - columnWidth;
        // This share keeps the knob bodies below the emblem in size and the captions inside the taiji field.
        const auto macroSide = juce::jmax(macroMinSide,
                                          juce::jmin(usable / 2, layout.stageArea.getHeight() - captionSpan) * macroPercent / 100);
        const auto slack = juce::jmax(0, usable - macroSide * 2);
        const auto macroY = layout.stageArea.getY() + macroTitleHeight
                          + juce::jmax(0, (layout.stageArea.getHeight() - captionSpan - macroSide) / 2);
        const auto yinX = layout.stageArea.getX() + slack / 2;
        const auto yangX = layout.stageArea.getRight() - slack / 2 - macroSide;

        layout.yinMacro = { yinX, macroY, macroSide, macroSide };
        layout.yangMacro = { yangX, macroY, macroSide, macroSide };
        layout.centreColumn = layout.stageArea.withSizeKeepingCentre(columnWidth, layout.stageArea.getHeight());

        const auto belowEmblem = space8 + captionHeight + balanceValueHeight + space4 + controlHeight + space8 + levelReadoutHeight;
        const auto gaugeSide = juce::jmin(columnWidth - 2 * (meterScaleWidth + meterWidth + space8),
                                          layout.centreColumn.getHeight() - belowEmblem);
        auto block = layout.centreColumn.withSizeKeepingCentre(columnWidth, gaugeSide + belowEmblem);
        const auto blockTop = block.getY();
        // The gauge arc sits in the rim around the taiji.
        layout.emblemArea = block.removeFromTop(gaugeSide).withSizeKeepingCentre(gaugeSide, gaugeSide)
                                .toFloat().reduced(static_cast<float>(gaugeSide) * emblemRim);
        block.removeFromTop(space8);
        layout.balanceArea = block.removeFromTop(captionHeight).withSizeKeepingCentre(toggleWidth, captionHeight);
        layout.balanceValueArea = block.removeFromTop(balanceValueHeight).withSizeKeepingCentre(toggleWidth + space32, balanceValueHeight);
        block.removeFromTop(space4);
        layout.link = block.removeFromTop(controlHeight).withSizeKeepingCentre(toggleWidth, controlHeight);

        const auto meterTop = blockTop + space16;
        const auto meterHeight = layout.link.getBottom() - meterTop;
        layout.inputMeter = { layout.centreColumn.getX() + meterScaleWidth, meterTop, meterWidth, meterHeight };
        layout.outputMeter = { layout.centreColumn.getRight() - meterScaleWidth - meterWidth, meterTop, meterWidth, meterHeight };

        block.removeFromTop(space8);
        const auto readoutWidth = columnWidth / 3;
        layout.inputReadout = block.removeFromLeft(readoutWidth);
        layout.outputReadout = block.removeFromRight(readoutWidth);
        layout.deltaReadout = block;

        const auto footY = macroY + macroSide + space4;
        layout.captions.push_back({ "YIN", { yinX, macroY - macroTitleHeight, macroSide, macroTitleHeight }, textTitle, true, Caption::Role::yin });
        layout.captions.push_back({ "YANG", { yangX, macroY - macroTitleHeight, macroSide, macroTitleHeight }, textTitle, true, Caption::Role::yang });
        layout.captions.push_back({ "ODD HARMONICS", { yinX, footY, macroSide, macroFootHeight }, textBody, true, Caption::Role::yinHarmonics });
        layout.captions.push_back({ "EVEN HARMONICS", { yangX, footY, macroSide, macroFootHeight }, textBody, true, Caption::Role::yangHarmonics });
        layout.captions.push_back({ "IN", { layout.inputMeter.getX() - space8, blockTop, meterWidth + space16, captionHeight }, textCaption, true, Caption::Role::yin });
        layout.captions.push_back({ "OUT", { layout.outputMeter.getX() - space8, blockTop, meterWidth + space16, captionHeight }, textCaption, true, Caption::Role::yang });
    }

    {
        // Trims and toggles, sharing one grid of caption, control and readout rows.
        const auto captionRow = layout.stripArea.withTrimmedTop(space8).withHeight(captionHeight);
        const auto readoutRow = layout.stripArea.withTrimmedTop(layout.stripArea.getHeight() - space8 - trimReadoutHeight)
                                    .withHeight(trimReadoutHeight);
        const auto controlRow = layout.stripArea.withTop(captionRow.getBottom()).withBottom(readoutRow.getY())
                                    .withSizeKeepingCentre(layout.stripArea.getWidth(), controlHeight);

        auto strip = layout.stripArea;
        layout.stripModules[1] = strip.removeFromRight(toggleWidth * 4 + space8 * 3 + space12 * 2);
        strip.removeFromRight(space12);
        layout.stripModules[0] = strip;

        auto trimCells = layout.stripModules[0].reduced(space12, 0);
        const auto trimWidth = trimCells.getWidth() / 3;
        const char* const trimNames[] = { "INPUT", "MIX", "OUTPUT" };
        for (std::size_t i = 0; i < layout.trims.size(); ++i) {
            const auto cell = trimCells.removeFromLeft(trimWidth);
            layout.captions.push_back({ trimNames[i], captionRow.withX(cell.getX()).withWidth(trimWidth), textCaption, true });
            layout.trims[i].bounds = cell.withTop(captionRow.getBottom() + space4).withBottom(readoutRow.getBottom());
            layout.trims[i].textBoxWidth = trimWidth;
            layout.trims[i].textBoxHeight = readoutRow.getHeight();
        }

        auto toggleCells = layout.stripModules[1].reduced(space12, 0);
        juce::Rectangle<int>* const toggles[] = { &layout.punish, &layout.analogFinish, &layout.autoGain, &layout.bypass };
        for (auto* toggle : toggles) {
            *toggle = controlRow.withX(toggleCells.removeFromLeft(toggleWidth).getX()).withWidth(toggleWidth);
            toggleCells.removeFromLeft(space8);
        }
        // MATCH at its longest is wider than the pill it belongs to.
        layout.compensationReadout = readoutRow.withX(layout.autoGain.getX()).withWidth(toggleWidth).expanded(space16, 0);
    }

    return layout;
}

juce::Rectangle<int> EditorLayout::emblemRepaintArea() const {
    if (!hasContent())
        return {};
    // Everything the editor paints from the macro values: the taiji field, which
    // overhangs the stage each way, the emblem inside it and the header stamp.
    return stageArea.expanded(0, stageArea.getHeight() * fieldOverhangPercent / 100 + 1).getUnion(headerArea);
}

float EditorLayout::gwaeHalf() const {
    return juce::jlimit(14.0f, 24.0f, static_cast<float>(stageArea.getHeight()) * 0.06f);
}

std::array<juce::Point<float>, 4> EditorLayout::gwaeCorners() const {
    // The stage corners lie outside the taiji ellipse at every window shape, so the glyphs frame it.
    const auto area = stageArea.toFloat().reduced(gwaeHalf() * 1.2f);
    return { area.getTopLeft(), area.getTopRight(), area.getBottomRight(), area.getBottomLeft() };
}

juce::Rectangle<float> EditorLayout::taijiField() const {
    const auto stage = stageArea.toFloat();
    return stage.withHeight(stage.getHeight() * fieldHeightRatio).withCentre(stage.getCentre());
}

} // namespace yinyeng::ui
