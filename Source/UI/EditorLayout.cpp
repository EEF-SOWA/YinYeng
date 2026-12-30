#include "EditorLayout.h"
#include "Tokens.h"


namespace yinyeng::ui {

using namespace tokens;

EditorLayout EditorLayout::compute(juce::Rectangle<int> localBounds) {
    EditorLayout layout;
    layout.bounds = localBounds;
    if (localBounds.getWidth() >= 1080 && localBounds.getHeight() >= 700)
        layout.metrics = &large;
    else if (localBounds.getWidth() >= 940 && localBounds.getHeight() >= 620)
        layout.metrics = &medium;
    const auto& m = *layout.metrics;
    auto content = localBounds.reduced(m.margin);

    layout.headerArea = content.removeFromTop(m.headerHeight);
    content.removeFromTop(space16);
    layout.stripArea = content.removeFromBottom(m.stripHeight);
    content.removeFromBottom(space16);
    layout.stageArea = content;

    {
        // Header: taiji mark, Mincho wordmark and the vermilion seal on the left; controls right.
        const auto rowY = layout.headerArea.getY() + m.captionHeight + space4;
        layout.headerRuleY = layout.headerArea.getBottom() + space8;
        layout.wordmarkArea = layout.headerArea.withHeight(m.controlHeight).withY(rowY).withWidth(m.wordmarkWidth);
        layout.sealArea = { layout.wordmarkArea.getRight() - sealWidth - space4,
                            rowY + (m.controlHeight - sealHeight) / 2, sealWidth, sealHeight };

        auto controls = layout.headerArea.withHeight(m.controlHeight).withY(rowY);
        controls.removeFromLeft(m.wordmarkWidth + m.headerGap);
        layout.quality = controls.removeFromLeft(m.qualityWidth);
        controls.removeFromLeft(m.headerGap);

        layout.bypass = controls.removeFromRight(m.bypassWidth);
        controls.removeFromRight(m.headerGap);
        layout.abCopy = controls.removeFromRight(m.iconButtonWidth);
        layout.abToggle = controls.removeFromRight(m.abWidth);
        controls.removeFromRight(m.headerGap);
        layout.redoButton = controls.removeFromRight(m.iconButtonWidth);
        layout.undoButton = controls.removeFromRight(m.iconButtonWidth);
        controls.removeFromRight(m.headerGap);
        layout.savePreset = controls.removeFromRight(m.saveWidth);
        controls.removeFromRight(m.headerGap);
        layout.presetNext = controls.removeFromRight(m.iconButtonWidth);
        layout.presetPrev = controls.removeFromLeft(m.iconButtonWidth);
        layout.presetBrowser = controls;
        layout.captions.push_back({ "QUALITY", { layout.quality.getX(), layout.quality.getY() - m.captionHeight - space4,
                                                 layout.quality.getWidth(), m.captionHeight }, m.caption, false });
        layout.captions.push_back({ "PRESET", { layout.presetPrev.getX(), layout.presetBrowser.getY() - m.captionHeight - space4,
                                                layout.presetNext.getRight() - layout.presetPrev.getX(), m.captionHeight }, m.caption, false });
    }

    {
        // Symmetric three-column stage: macro columns flank the centre column.
        const auto columnWidth = juce::jlimit(centreColumnMin, m.centreColumnMax,
                                              layout.stageArea.getWidth() * centreColumnPermille / 1000);
        layout.centreColumn = layout.stageArea.withSizeKeepingCentre(columnWidth, layout.stageArea.getHeight());
        const auto left = layout.stageArea.withRight(layout.centreColumn.getX());
        const auto right = layout.stageArea.withLeft(layout.centreColumn.getRight());

        // Macro side follows both the column width and the stage height; the readout sits below the dial.
        const auto availW = juce::jmin(left.getWidth(), right.getWidth()) - space24;
        // Keep breathing room for the title above and the foot caption below the dial.
        const auto availH = layout.stageArea.getHeight()
                          - (macroTitleHeight + macroFootHeight + m.macroReadoutHeight + space12 * 4);
        const auto side = juce::jlimit(macroMinSide, m.macroMaxSide, juce::jmin(availW, availH));
        const auto macroTotal = side + m.macroReadoutHeight;
        const auto titleSpan = macroTitleHeight + macroFootHeight + space4;
        const auto macroY = layout.stageArea.getY() + macroTitleHeight + space4
                          + juce::jmax(0, (layout.stageArea.getHeight() - titleSpan - macroTotal) / 2);
        layout.yinMacro = { left.getCentreX() - side / 2, macroY, side, macroTotal };
        layout.yangMacro = { right.getCentreX() - side / 2, macroY, side, macroTotal };
        layout.yinTitleArea = { layout.yinMacro.getX(), layout.yinMacro.getY() - macroTitleHeight - space4, side, macroTitleHeight };
        layout.yangTitleArea = { layout.yangMacro.getX(), layout.yangMacro.getY() - macroTitleHeight - space4, side, macroTitleHeight };
        layout.yinFootArea = { layout.yinMacro.getX(), layout.yinMacro.getBottom() + space4, side, macroFootHeight };
        layout.yangFootArea = { layout.yangMacro.getX(), layout.yangMacro.getBottom() + space4, side, macroFootHeight };
        layout.captions.push_back({ "ODD HARMONICS", layout.yinFootArea, m.caption, true });
        layout.captions.push_back({ "EVEN HARMONICS", layout.yangFootArea, m.caption, true });

        auto column = layout.centreColumn;
        const auto previewHeight = juce::jlimit(previewMinHeight, previewMaxHeight,
                                                layout.centreColumn.getHeight() * previewHeightPercent / 100);
        layout.previewWell = column.removeFromTop(previewHeight);
        column.removeFromTop(space8);

        layout.balanceRow = column.removeFromTop(m.controlHeight);
        // Left/right slicing: emblem flush with the preview well's left edge, LINK flush with its right edge.
        const auto linkWidth = juce::jlimit(linkMinWidth, linkMaxWidth, columnWidth / 3);
        layout.balanceEmblem = { layout.previewWell.getX(), layout.balanceRow.getY() + (m.controlHeight - balanceEmblemSize) / 2,
                                 balanceEmblemSize, balanceEmblemSize };
        auto row = layout.balanceRow;
        layout.link = row.removeFromRight(linkWidth);
        layout.balanceValueArea = { layout.balanceEmblem.getRight() + space8, layout.balanceRow.getY(),
                                    columnWidth - balanceEmblemSize - space8 - linkWidth - space8, m.controlHeight };
        column.removeFromTop(space12);
        layout.previewDivider = column.removeFromTop(1);
        column.removeFromTop(space12);

        layout.meterCaptionRow = column.removeFromTop(m.captionHeight);
        column.removeFromTop(space4);
        column.removeFromBottom(m.levelReadoutHeight);
        column.removeFromBottom(labelGap);
        {
            const auto readoutsY = column.getBottom() + labelGap;
            auto readouts = layout.centreColumn.withHeight(m.levelReadoutHeight).withY(readoutsY);
            const auto third = readouts.getWidth() / 3;
            layout.inputReadout = readouts.removeFromLeft(third);
            layout.outputReadout = readouts.removeFromRight(third);
            layout.deltaReadout = readouts;
        }

        // Adjacent meters with the shared scale column between them.
        const auto clusterWidth = m.meterWidth * 2 + meterScaleWidth;
        const auto clusterX = layout.centreColumn.getCentreX() - clusterWidth / 2;
        layout.inputMeter = { clusterX, column.getY(), m.meterWidth, column.getHeight() };
        layout.meterScale = { layout.inputMeter.getRight(), column.getY(), meterScaleWidth, column.getHeight() };
        layout.outputMeter = { layout.meterScale.getRight(), column.getY(), m.meterWidth, column.getHeight() };
        layout.captions.push_back({ "IN", { layout.inputMeter.getX() - space8, layout.meterCaptionRow.getY(),
                                            layout.inputMeter.getWidth() + space16, m.captionHeight }, m.caption, true });
        layout.captions.push_back({ "OUT", { layout.outputMeter.getX() - space8, layout.meterCaptionRow.getY(),
                                             layout.outputMeter.getWidth() + space16, m.captionHeight }, m.caption, true });
    }

    {
        // Bottom console strip: trims left, character toggles middle, AUTO GAIN + MATCH right.
        const auto trimCaptionRow = layout.stripArea.withTrimmedTop(space8).withHeight(m.captionHeight);
        const auto trimReadoutRow = layout.stripArea.withTrimmedTop(m.stripHeight - space8 - m.trimReadoutHeight)
                                        .withHeight(m.trimReadoutHeight);
        auto strip = layout.stripArea.reduced(space16, 0);

        const auto controlRowY = (trimCaptionRow.getBottom() + space4 + trimReadoutRow.getY() - m.controlHeight) / 2;
        // LEVEL MATCH bay: AUTO GAIN immediately left of the recessed MATCH well, with MATCH centred above it.
        const auto autoGainWidth = 104;
        const auto wellWidth = matchWidth - autoGainWidth - space8;
        const auto matchBay = strip.removeFromRight(autoGainWidth + space8 + wellWidth);
        layout.matchDividerX = matchBay.getX() - space16;
        layout.autoGain = { matchBay.getX(), controlRowY, autoGainWidth, m.controlHeight };
        layout.compensationReadout = { layout.autoGain.getRight() + space8, controlRowY, wellWidth, m.controlHeight };
        layout.captions.push_back({ "MATCH", { layout.compensationReadout.getX(), trimCaptionRow.getY(),
                                               layout.compensationReadout.getWidth(), m.captionHeight }, m.caption, true });
        strip.removeFromRight(space16);

        const auto trimsWidth = juce::jlimit(216, 264, strip.getWidth() * 28 / 100);
        auto trimsArea = strip.removeFromLeft(trimsWidth);
        layout.stripDividerX = trimsArea.getRight() + space16;
        strip.removeFromLeft(space16);
        const auto middle = strip;

        auto trimCells = trimsArea;
        const auto trimWidth = trimCells.getWidth() / 3;
        const char* const trimNames[] = { "INPUT", "MIX", "OUTPUT" };
        for (std::size_t i = 0; i < layout.trims.size(); ++i) {
            const auto cell = trimCells.removeFromLeft(trimWidth);
            const auto captionArea = trimCaptionRow.withX(cell.getX()).withWidth(cell.getWidth());
            layout.captions.push_back({ trimNames[i], captionArea, m.caption, true });
            if (i == 2)
                layout.outputCaptionArea = captionArea;
            layout.trims[i] = cell.withTop(trimCaptionRow.getBottom() + space4).withBottom(trimReadoutRow.getBottom());
        }

        const auto gap = space12;
        const auto width = juce::jlimit(64, juce::jmin(toggleMaxWidth, (middle.getWidth() - gap) / 2),
                                        juce::jlimit(toggleMinWidth, toggleMaxWidth, middle.getWidth() * 2 / 5));
        const auto groupWidth = width * 2 + gap;
        const auto groupX = middle.getCentreX() - groupWidth / 2;
        layout.punish = { groupX, controlRowY, width, m.controlHeight };
        layout.analogFinish = { groupX + width + gap, controlRowY, width, m.controlHeight };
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
