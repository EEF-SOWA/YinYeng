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

    const auto headerRowY = layout.headerArea.getY() + captionHeight + space4;
    layout.wordmarkArea = layout.headerArea.withWidth(wordmarkWidth);

    {
        // Quality, preset, save and bypass align right, leaving the wordmark the left.
        const auto controlsWidth = juce::jmin(selectorsMaxWidth,
                                              layout.headerArea.getWidth() - wordmarkWidth - space12);
        auto header = layout.headerArea;
        auto controls = header.removeFromRight(controlsWidth);
        layout.bypass = controls.removeFromRight(bypassWidth).withY(headerRowY).withHeight(controlHeight);
        controls.removeFromRight(space16);
        layout.savePreset = controls.removeFromRight(saveWidth).withY(headerRowY).withHeight(controlHeight);
        controls.removeFromRight(space8);
        layout.quality = controls.removeFromLeft(qualityWidth).withY(headerRowY).withHeight(controlHeight);
        controls.removeFromLeft(space12);
        layout.presetBrowser = controls.withY(headerRowY).withHeight(controlHeight);
        layout.captions.push_back({ "QUALITY", { layout.quality.getX(), layout.headerArea.getY(), layout.quality.getWidth(), captionHeight }, textCaption, false });
        layout.captions.push_back({ "PRESET", { layout.presetBrowser.getX(), layout.headerArea.getY(), layout.presetBrowser.getWidth(), captionHeight }, textCaption, false });
    }

    {
        // The macro pair flanks the centre balance column, symmetric about the window.
        const auto columnWidth = localBounds.getWidth() * centreColumnPermille / 1000;
        const auto captionSpan = macroTitleHeight + space4 * 2 + macroFootHeight;
        const auto usable = layout.stageArea.getWidth() - columnWidth;
        const auto macroSide = juce::jmax(macroMinSide,
                                          juce::jmin(usable / 2, layout.stageArea.getHeight() - captionSpan) * macroPercent / 100);
        const auto cappedSide = juce::jmin(macroSide, macroMaxSide);
        const auto slack = juce::jmax(0, usable - cappedSide * 2);
        const auto macroY = layout.stageArea.getY() + macroTitleHeight + space4
                          + juce::jmax(0, (layout.stageArea.getHeight() - captionSpan - cappedSide) / 2);
        const auto yinX = layout.stageArea.getX() + slack / 2;
        const auto yangX = layout.stageArea.getRight() - slack / 2 - cappedSide;

        layout.yinMacro = { yinX, macroY, cappedSide, cappedSide };
        layout.yangMacro = { yangX, macroY, cappedSide, cappedSide };
        layout.centreColumn = layout.stageArea.withSizeKeepingCentre(columnWidth, layout.stageArea.getHeight());

        const auto footY = macroY + cappedSide + space4;
        layout.captions.push_back({ "YIN", { yinX, macroY - macroTitleHeight - space4, cappedSide, macroTitleHeight }, textBody, true, Caption::Role::yin });
        layout.captions.push_back({ "YANG", { yangX, macroY - macroTitleHeight - space4, cappedSide, macroTitleHeight }, textBody, true, Caption::Role::yang });
        layout.captions.push_back({ "ODD HARMONICS", { yinX, footY, cappedSide, macroFootHeight }, textCaption, true });
        layout.captions.push_back({ "EVEN HARMONICS", { yangX, footY, cappedSide, macroFootHeight }, textCaption, true });

        // Meters flank the balance block inside the centre column.
        const auto meterTop = layout.stageArea.getY() + captionHeight + space4;
        const auto meterBottom = layout.stageArea.getBottom() - levelReadoutHeight - space8;
        layout.inputMeter = { layout.centreColumn.getX() + space8 + meterScaleWidth, meterTop,
                              meterWidth, meterBottom - meterTop };
        layout.outputMeter = { layout.centreColumn.getRight() - space8 - meterScaleWidth - meterWidth, meterTop,
                               meterWidth, meterBottom - meterTop };
        layout.captions.push_back({ "IN", { layout.inputMeter.getCentreX() - space16, layout.stageArea.getY(), space32, captionHeight }, textCaption, true });
        layout.captions.push_back({ "OUT", { layout.outputMeter.getCentreX() - space16, layout.stageArea.getY(), space32, captionHeight }, textCaption, true });

        const auto readoutRow = layout.stageArea.withTop(layout.stageArea.getBottom() - levelReadoutHeight);
        const auto readoutWidth = layout.centreColumn.getWidth() / 3;
        auto readouts = layout.centreColumn.withY(readoutRow.getY()).withHeight(levelReadoutHeight);
        layout.inputReadout = readouts.removeFromLeft(readoutWidth);
        layout.outputReadout = readouts.removeFromRight(readoutWidth);
        layout.deltaReadout = readouts;

        const auto innerLeft = layout.inputMeter.getRight();
        const auto innerRight = layout.outputMeter.getX();
        const auto innerWidth = innerRight - innerLeft;
        const auto linkWidth = juce::jlimit(88, 120, innerWidth - space16);
        const auto barWidth = juce::jlimit(84, 144, innerWidth - space24);
        const auto meterHeight = layout.inputMeter.getHeight();
        const auto emblemSize = juce::jlimit(balanceEmblemMin, balanceEmblemMax,
                                             juce::jmin(innerWidth - space32, meterHeight / 3));
        const auto groupHeight = emblemSize + space16 + captionHeight + space4 + balanceValueHeight + space8
                               + balanceBarHeight + space16 + controlHeight;
        const auto groupTop = meterTop + juce::jmax(0, (meterHeight - groupHeight) / 2);

        layout.balanceEmblem = { innerLeft + (innerWidth - emblemSize) / 2, groupTop, emblemSize, emblemSize };
        layout.balanceArea = { innerLeft, layout.balanceEmblem.getBottom() + space16, innerWidth, captionHeight };
        layout.balanceValueArea = { innerLeft, layout.balanceArea.getBottom() + space4, innerWidth, balanceValueHeight };
        layout.balanceBar = { layout.balanceValueArea.getCentreX() - barWidth / 2,
                              layout.balanceValueArea.getBottom() + space8, barWidth, balanceBarHeight };
        layout.link = { layout.balanceBar.getCentreX() - linkWidth / 2,
                        layout.balanceBar.getBottom() + space16, linkWidth, controlHeight };
        layout.captions.push_back({ "BALANCE", layout.balanceArea, textCaption, true });
    }

    {
        // One bottom console strip: trims left, hardware toggles middle, recessed MATCH display right.
        const auto captionRow = layout.stripArea.withTrimmedTop(space8).withHeight(captionHeight);
        const auto readoutRow = layout.stripArea.withTrimmedTop(stripHeight - space8 - trimReadoutHeight)
                                    .withHeight(trimReadoutHeight);
        const auto controlRow = layout.stripArea.withTop(captionRow.getBottom()).withBottom(readoutRow.getY())
                                    .withSizeKeepingCentre(layout.stripArea.getWidth(), controlHeight);

        auto strip = layout.stripArea.reduced(space12, space8);
        auto matchArea = strip.removeFromRight(matchWidth);
        layout.matchDividerX = matchArea.getX() - space8;
        strip.removeFromRight(space16);
        const auto trimsWidth = juce::jlimit(216, 288, strip.getWidth() * trimsPercent / 100);
        auto trimsArea = strip.removeFromLeft(trimsWidth);
        strip.removeFromLeft(space16);
        const auto togglesArea = strip;
        layout.stripDividerX = layout.stripArea.getX() + space12 + trimsWidth + space8;

        auto trimCells = trimsArea;
        const auto trimWidth = trimCells.getWidth() / 3;
        const char* const trimNames[] = { "INPUT", "MIX", "OUTPUT" };
        for (std::size_t i = 0; i < layout.trims.size(); ++i) {
            const auto cell = trimCells.removeFromLeft(trimWidth);
            layout.captions.push_back({ trimNames[i], captionRow.withX(cell.getX()).withWidth(cell.getWidth()), textCaption, true });
            layout.trims[i].bounds = cell.withTop(captionRow.getBottom() + space4).withBottom(readoutRow.getBottom());
            layout.trims[i].textBoxWidth = trimWidth;
            layout.trims[i].textBoxHeight = readoutRow.getHeight();
        }
        // Anchor MATCH readout bottom to the trim readout row, with its caption sitting directly above it
        // and aligned cleanly with the hardware toggle row beside it.
        layout.matchWell = matchArea.withTop(readoutRow.getBottom() - matchWellHeight)
                               .withBottom(readoutRow.getBottom())
                               .reduced(space4, 0);
        layout.compensationReadout = layout.matchWell;
        layout.captions.push_back({ "MATCH",
                                    { matchArea.getX(), layout.matchWell.getY() - captionHeight - labelGap,
                                      matchArea.getWidth(), captionHeight },
                                    textCaption, true });

        juce::Rectangle<int>* const toggles[] = { &layout.punish, &layout.analogFinish, &layout.autoGain };
        const auto gap = space8;
        const auto cellWidth = (togglesArea.getWidth() - gap * 2) / 3;
        auto x = togglesArea.getX();
        for (auto* toggle : toggles) {
            *toggle = { x, controlRow.getY(), cellWidth, controlHeight };
            x += cellWidth + gap;
        }
    }

    return layout;
}

juce::Rectangle<int> EditorLayout::balanceRepaintArea() const {
    if (!hasContent())
        return {};
    // Everything painted from the live macro and bypass values: emblem, balance readout and bar.
    return balanceEmblem.getUnion(balanceBar.expanded(0, 4)).getUnion(balanceValueArea).expanded(2);
}

} // namespace yinyeng::ui
