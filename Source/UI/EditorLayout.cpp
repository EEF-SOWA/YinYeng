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
    content.removeFromBottom(space16);
    layout.stageArea = content;

    {
        // Header: taiji mark, Mincho wordmark and the vermilion seal on the left; controls right.
        const auto rowY = layout.headerArea.getY() + captionHeight + space4;
        layout.headerRuleY = layout.headerArea.getBottom() + space8;
        layout.wordmarkArea = layout.headerArea.withHeight(controlHeight).withY(rowY).withWidth(wordmarkWidth);
        layout.sealArea = { layout.wordmarkArea.getRight() - sealWidth - space8,
                            rowY + (controlHeight - sealHeight) / 2, sealWidth, sealHeight };

        auto controls = layout.headerArea.withHeight(controlHeight).withY(rowY);
        controls.removeFromLeft(wordmarkWidth + space12);
        layout.bypass = controls.removeFromRight(bypassWidth);
        controls.removeFromRight(space12);
        layout.savePreset = controls.removeFromRight(saveWidth);
        controls.removeFromRight(space8);
        layout.quality = controls.removeFromLeft(qualityWidth);
        controls.removeFromLeft(space12);
        layout.presetBrowser = controls;
        layout.captions.push_back({ "QUALITY", { layout.quality.getX(), layout.quality.getY() - captionHeight - space4,
                                                 layout.quality.getWidth(), captionHeight }, textCaption, false });
        layout.captions.push_back({ "PRESET", { layout.presetBrowser.getX(), layout.presetBrowser.getY() - captionHeight - space4,
                                                layout.presetBrowser.getWidth(), captionHeight }, textCaption, false });
    }

    {
        // Symmetric three-column stage: macro columns flank the centre column.
        const auto columnWidth = juce::jlimit(centreColumnMin, centreColumnMax,
                                              layout.stageArea.getWidth() * centreColumnPermille / 1000);
        layout.centreColumn = layout.stageArea.withSizeKeepingCentre(columnWidth, layout.stageArea.getHeight());
        const auto left = layout.stageArea.withRight(layout.centreColumn.getX());
        const auto right = layout.stageArea.withLeft(layout.centreColumn.getRight());

        // Macro side follows both the column width and the stage height; the readout sits below the dial.
        const auto availW = juce::jmin(left.getWidth(), right.getWidth()) - space24;
        // Keep breathing room for the title above and the foot caption below the dial.
        const auto availH = layout.stageArea.getHeight()
                          - (macroTitleHeight + macroFootHeight + macroReadoutHeight + space16 * 4);
        const auto side = juce::jlimit(macroMinSide, macroMaxSide, juce::jmin(availW, availH));
        const auto macroTotal = side + macroReadoutHeight;
        const auto titleSpan = macroTitleHeight + macroFootHeight + space4;
        const auto macroY = layout.stageArea.getY() + macroTitleHeight + space4
                          + juce::jmax(0, (layout.stageArea.getHeight() - titleSpan - macroTotal) / 2);
        layout.yinMacro = { left.getCentreX() - side / 2, macroY, side, macroTotal };
        layout.yangMacro = { right.getCentreX() - side / 2, macroY, side, macroTotal };
        layout.yinTitleArea = { layout.yinMacro.getX(), layout.yinMacro.getY() - macroTitleHeight - space4, side, macroTitleHeight };
        layout.yangTitleArea = { layout.yangMacro.getX(), layout.yangMacro.getY() - macroTitleHeight - space4, side, macroTitleHeight };
        layout.yinFootArea = { layout.yinMacro.getX(), layout.yinMacro.getBottom() + space4, side, macroFootHeight };
        layout.yangFootArea = { layout.yangMacro.getX(), layout.yangMacro.getBottom() + space4, side, macroFootHeight };
        layout.captions.push_back({ "ODD HARMONICS", layout.yinFootArea, textCaption, true });
        layout.captions.push_back({ "EVEN HARMONICS", layout.yangFootArea, textCaption, true });

        auto column = layout.centreColumn;
        const auto previewHeight = juce::jlimit(previewMinHeight, previewMaxHeight,
                                                layout.centreColumn.getHeight() * previewHeightPercent / 100);
        layout.previewWell = column.removeFromTop(previewHeight);
        column.removeFromTop(space8);

        layout.balanceRow = column.removeFromTop(controlHeight);
        // Left/right slicing: emblem flush with the preview well's left edge, LINK flush with its right edge.
        const auto linkWidth = juce::jlimit(linkMinWidth, linkMaxWidth, columnWidth / 3);
        layout.balanceEmblem = { layout.previewWell.getX(), layout.balanceRow.getY() + (controlHeight - balanceEmblemSize) / 2,
                                 balanceEmblemSize, balanceEmblemSize };
        auto row = layout.balanceRow;
        layout.link = row.removeFromRight(linkWidth);
        layout.balanceValueArea = { layout.balanceEmblem.getRight() + space8, layout.balanceRow.getY(),
                                    columnWidth - balanceEmblemSize - space8 - linkWidth - space8, controlHeight };
        column.removeFromTop(space12);
        layout.previewDivider = column.removeFromTop(1);
        column.removeFromTop(space12);

        layout.meterCaptionRow = column.removeFromTop(captionHeight);
        column.removeFromTop(space4);
        column.removeFromBottom(levelReadoutHeight);
        column.removeFromBottom(labelGap);
        {
            const auto readoutsY = column.getBottom() + labelGap;
            auto readouts = layout.centreColumn.withHeight(levelReadoutHeight).withY(readoutsY);
            const auto third = readouts.getWidth() / 3;
            layout.inputReadout = readouts.removeFromLeft(third);
            layout.outputReadout = readouts.removeFromRight(third);
            layout.deltaReadout = readouts;
        }

        // Adjacent meters with the shared scale column between them.
        const auto clusterWidth = meterWidth * 2 + meterScaleWidth;
        const auto clusterX = layout.centreColumn.getCentreX() - clusterWidth / 2;
        layout.inputMeter = { clusterX, column.getY(), meterWidth, column.getHeight() };
        layout.meterScale = { layout.inputMeter.getRight(), column.getY(), meterScaleWidth, column.getHeight() };
        layout.outputMeter = { layout.meterScale.getRight(), column.getY(), meterWidth, column.getHeight() };
        layout.captions.push_back({ "IN", { layout.inputMeter.getX() - space8, layout.meterCaptionRow.getY(),
                                            layout.inputMeter.getWidth() + space16, captionHeight }, textCaption, true });
        layout.captions.push_back({ "OUT", { layout.outputMeter.getX() - space8, layout.meterCaptionRow.getY(),
                                             layout.outputMeter.getWidth() + space16, captionHeight }, textCaption, true });
    }

    {
        // Bottom console strip: trims left, character toggles middle, AUTO GAIN + MATCH right.
        const auto trimCaptionRow = layout.stripArea.withTrimmedTop(space8).withHeight(captionHeight);
        const auto trimReadoutRow = layout.stripArea.withTrimmedTop(stripHeight - space8 - trimReadoutHeight)
                                        .withHeight(trimReadoutHeight);
        auto strip = layout.stripArea.reduced(space16, 0);

        const auto controlRowY = trimReadoutRow.getY() - labelGap - controlHeight;
        // LEVEL MATCH bay: AUTO GAIN immediately left of the recessed MATCH well, with MATCH centred above it.
        const auto autoGainWidth = 104;
        const auto wellWidth = matchWidth - autoGainWidth;
        const auto matchBay = strip.removeFromRight(autoGainWidth + space8 + wellWidth);
        layout.matchDividerX = matchBay.getX() - space16;
        layout.autoGain = { matchBay.getX(), controlRowY, autoGainWidth, controlHeight };
        layout.compensationReadout = { layout.autoGain.getRight() + space8, controlRowY, wellWidth, controlHeight };
        layout.captions.push_back({ "MATCH", { layout.compensationReadout.getX(), controlRowY - captionHeight - space4,
                                               layout.compensationReadout.getWidth(), captionHeight }, textCaption, true });
        strip.removeFromRight(space16);

        const auto trimsWidth = juce::jlimit(216, 264, strip.getWidth() * 28 / 100);
        auto trimsArea = strip.removeFromLeft(trimsWidth);
        layout.stripDividerX = trimsArea.getRight() + space16;
        strip.removeFromLeft(space16);
        strip.removeFromRight(space16);
        const auto middle = strip;

        auto trimCells = trimsArea;
        const auto trimWidth = trimCells.getWidth() / 3;
        const char* const trimNames[] = { "INPUT", "MIX", "OUTPUT" };
        for (std::size_t i = 0; i < layout.trims.size(); ++i) {
            const auto cell = trimCells.removeFromLeft(trimWidth);
            const auto captionArea = trimCaptionRow.withX(cell.getX()).withWidth(cell.getWidth());
            layout.captions.push_back({ trimNames[i], captionArea, textCaption, true });
            if (i == 2)
                layout.outputCaptionArea = captionArea;
            layout.trims[i].bounds = cell.withTop(trimCaptionRow.getBottom() + space4).withBottom(trimReadoutRow.getBottom());
            layout.trims[i].textBoxWidth = trimWidth;
            layout.trims[i].textBoxHeight = trimReadoutHeight;
        }

        const auto gap = space12;
        const auto width = juce::jlimit(64, juce::jmin(toggleMaxWidth, (middle.getWidth() - gap) / 2),
                                        juce::jlimit(toggleMinWidth, toggleMaxWidth, middle.getWidth() * 2 / 5));
        const auto groupWidth = width * 2 + gap;
        const auto groupX = middle.getCentreX() - groupWidth / 2;
        layout.punish = { groupX, controlRowY, width, controlHeight };
        layout.analogFinish = { groupX + width + gap, controlRowY, width, controlHeight };
    }

    return layout;
}

juce::Rectangle<int> EditorLayout::balanceRepaintArea() const {
    if (!hasContent())
        return {};
    // Preview, balance row and the live separator: everything painted from the harmonic parameters.
    return previewWell.getUnion(balanceRow).getUnion(previewDivider).expanded(2);
}

} // namespace yinyeng::ui
