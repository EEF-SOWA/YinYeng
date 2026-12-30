#include "LookAndFeel.h"
#include "ParameterIds.h"
#include "Tokens.h"
#include "YinYengFonts.h"

#include <cmath>

using namespace yinyeng::ui;
using namespace yinyeng::ui::tokens;

namespace {
juce::Colour roleTint(int role, const YinYengPalette& palette) {
    if (role == YinYengLookAndFeel::macroYin)
        return palette.yin;
    if (role == YinYengLookAndFeel::macroYang)
        return palette.yang;
    return palette.text;
}

int roleOf(const juce::Slider& slider) {
    return static_cast<int>(slider.getProperties().getWithDefault("macroRole", 0));
}

juce::Font barlowFont(const juce::Typeface::Ptr& face, float size) {
    return juce::Font(juce::FontOptions(face).withHeight(size));
}

juce::Font minchoFont(const juce::Typeface::Ptr& face, float size) {
    // Shippori's line box is 1.45 em; its own 0.88/0.12 em box keeps the size.
    return juce::Font(juce::FontOptions(face).withHeight(size).withAscentOverride(0.88f).withDescentOverride(0.12f));
}

// Capsule edge: 0 = standalone, 1 = left end, 2 = middle, 3 = right end.
juce::Rectangle<float> capsuleBounds(juce::Rectangle<int> localBounds, int edge) noexcept {
    auto b = localBounds.toFloat().reduced(0.0f, 1.0f);
    if (edge == 0 || edge == 1)
        b.removeFromLeft(1.0f);
    if (edge == 0 || edge == 3)
        b.removeFromRight(1.0f);
    return b;
}

juce::Path capsulePath(juce::Rectangle<float> bounds, float radius, int edge) {
    const auto roundLeft = (edge == 0 || edge == 1);
    const auto roundRight = (edge == 0 || edge == 3);
    juce::Path path;
    path.addRoundedRectangle(bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                             radius, radius, roundLeft, roundRight, roundLeft, roundRight);
    return path;
}

constexpr int kMacroTickCount = 21;
constexpr float kDefaultRotaryStart = juce::MathConstants<float>::pi * 1.25f;
constexpr float kDefaultRotaryEnd   = juce::MathConstants<float>::pi * 2.75f;

const std::array<juce::Point<float>, kMacroTickCount>& defaultMacroTickDirs() noexcept {
    static const auto dirs = [] {
        std::array<juce::Point<float>, kMacroTickCount> out {};
        for (int i = 0; i < kMacroTickCount; ++i) {
            const auto t = static_cast<float>(i) / static_cast<float>(kMacroTickCount - 1);
            const auto a = kDefaultRotaryStart + t * (kDefaultRotaryEnd - kDefaultRotaryStart);
            out[static_cast<std::size_t>(i)] = { std::sin(a), -std::cos(a) };
        }
        return out;
    }();
    return dirs;
}
} // namespace

const juce::Image& YinYengLookAndFeel::getBackdropTile() const {
    if (!backdropTile.isValid()) {
        constexpr int kTileSize = 64;
        // Opaque RGB image avoids per-pixel alpha blending across the full window.
        backdropTile = juce::Image(juce::Image::RGB, kTileSize, kTileSize, false);
        juce::Graphics bg(backdropTile);
        bg.setGradientFill(juce::ColourGradient(palette.backgroundTop, { 0.0f, 0.0f },
                                                palette.background, { static_cast<float>(kTileSize), static_cast<float>(kTileSize) },
                                                false));
        bg.fillRect(0, 0, kTileSize, kTileSize);
    }
    return backdropTile;
}

const juce::Path& YinYengLookAndFeel::getCachedDryWavePath(juce::Rectangle<float> plotArea,
                                                           const std::array<float, 64>& dryWave) const {
    if (cachedDryPlotArea != plotArea || cachedDryWavePath.isEmpty()) {
        cachedDryPlotArea = plotArea;
        const auto midY = plotArea.getCentreY();
        const auto amplitude = plotArea.getHeight() * 0.5f - 1.0f;
        juce::Path dryPath;
        for (int k = 0; k <= 64; ++k) {
            const auto t = static_cast<float>(k) / 64.0f;
            const auto pt = juce::Point<float>(plotArea.getX() + plotArea.getWidth() * t,
                                               midY - amplitude * dryWave[static_cast<std::size_t>(k % 64)] * 0.78f);
            if (k == 0)
                dryPath.startNewSubPath(pt);
            else
                dryPath.lineTo(pt);
        }
        cachedDryWavePath.clear();
        float dashLengths[] { 2.6f, 2.4f };
        juce::PathStrokeType(1.0f).createDashedStroke(cachedDryWavePath, dryPath, dashLengths, 2);
    }
    return cachedDryWavePath;
}

YinYengLookAndFeel::YinYengLookAndFeel()
    : mediumFace(juce::Typeface::createSystemTypefaceFor(YinYengFonts::BarlowMedium_ttf,
                                                         YinYengFonts::BarlowMedium_ttfSize)),
      semiBoldFace(juce::Typeface::createSystemTypefaceFor(YinYengFonts::BarlowSemiBold_ttf,
                                                           YinYengFonts::BarlowSemiBold_ttfSize)),
      wordmarkFace(juce::Typeface::createSystemTypefaceFor(YinYengFonts::ShipporiMinchoSemiBold_ttf,
                                                           YinYengFonts::ShipporiMinchoSemiBold_ttfSize)) {
    applyPalette();
}

void YinYengLookAndFeel::applyPalette() {
    palette = yinyeng::ui::defaultPalette();
    setColour(juce::ResizableWindow::backgroundColourId, palette.background);
    setColour(juce::Label::textColourId, palette.text);
    setColour(juce::Slider::textBoxTextColourId, palette.text);
    setColour(juce::Slider::textBoxHighlightColourId, palette.yin.withAlpha(0.35f));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ComboBox::textColourId, palette.text);
    setColour(juce::ComboBox::backgroundColourId, palette.control);
    setColour(juce::ComboBox::outlineColourId, palette.hairline);
    setColour(juce::ComboBox::arrowColourId, palette.textMuted);
    setColour(juce::PopupMenu::backgroundColourId, palette.panel);
    setColour(juce::PopupMenu::textColourId, palette.text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, palette.yin.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, palette.text);
    setColour(juce::PopupMenu::headerTextColourId, palette.textMuted);
    setColour(juce::TooltipWindow::backgroundColourId, palette.panel);
    setColour(juce::TooltipWindow::textColourId, palette.text);
    setColour(juce::TooltipWindow::outlineColourId, palette.hairline);
    setColour(juce::ToggleButton::textColourId, palette.text);
    setColour(juce::TextButton::buttonColourId, palette.control);
    setColour(juce::TextButton::textColourOffId, palette.text);
    setColour(juce::AlertWindow::backgroundColourId, palette.panel);
    setColour(juce::AlertWindow::textColourId, palette.text);
    setColour(juce::AlertWindow::outlineColourId, palette.giltRule);
    setColour(juce::TextEditor::backgroundColourId, palette.surfaceWell);
    setColour(juce::TextEditor::textColourId, palette.text);
    setColour(juce::TextEditor::outlineColourId, palette.hairlineStrong);
    setColour(juce::TextEditor::focusedOutlineColourId, palette.yin);
    setColour(juce::TextEditor::highlightColourId, palette.yin.withAlpha(0.35f));
    setColour(juce::TextEditor::highlightedTextColourId, palette.text);
    setColour(juce::CaretComponent::caretColourId, palette.text);
}

void YinYengLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle,
                                          juce::Slider& slider) {
    const auto fullBounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto role = roleOf(slider);
    const auto isMacro = (role != macroNone);
    // JUCE already excludes the TextBoxBelow from the bounds passed to the rotary look-and-feel.
    const auto bounds = fullBounds;
    const auto side = juce::jmin(bounds.getWidth(), bounds.getHeight());
    if (role == macroYang && linkedYangPosition >= 0.0f)
        sliderPos = linkedYangPosition;
    const auto isBipolar = !isMacro && slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto hovered = slider.isEnabled() && slider.isMouseOverOrDragging(true);
    const auto isOutputDrive = slider.getComponentID() == yinyeng::params::kOutput && slider.getValue() > 0.05;
    const auto centre = bounds.getCentre();
    const auto radius = side * 0.5f - 0.5f;
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto midAngle = 0.5f * (startAngle + endAngle);
    const auto dirAt = [](float a) { return juce::Point<float>(std::sin(a), -std::cos(a)); };

    // Fade the finished knob as one layer so ticks, arc, bezel and cap dim together.
    const auto dimmed = !slider.isEnabled() || (isMacro && bypassed);
    if (dimmed)
        g.beginTransparencyLayer(0.55f);

    if (isMacro) {
        const auto isYang = role == macroYang;
        const auto track = isYang ? palette.yangTrack : palette.yinTrack;
        const auto capTop = isYang ? palette.porcelainCapTop : palette.sumiCapTop;
        const auto capBottom = isYang ? palette.porcelainCapBottom : palette.sumiCapBottom;
        const auto pointer = isYang ? palette.porcelainPointer : palette.yin;
        const auto rimLight = isYang ? palette.text : palette.hairlineStrong;
        const auto rimShadow = palette.shadow;

        // Recessed value arc channel with optional lit arc.
        const auto arcRadius = radius - 18.0f;
        const auto trackWidth = 3.2f;
        juce::Path arcPath;
        arcPath.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(track);
        g.strokePath(arcPath, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (sliderPos > 0.0005f) {
            const auto accent = isYang ? palette.yang : palette.yin;
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            // Active outer value arc: celadon for YIN, warm gilt for YANG, with a soft outer halo.
            g.setColour(accent.withAlpha(hovered ? 0.30f : 0.20f));
            g.strokePath(value, juce::PathStrokeType(trackWidth + 5.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(accent.withAlpha(hovered ? 1.0f : 0.94f));
            g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto tipPos = centre + dirAt(angle) * arcRadius;
            g.setColour(accent.brighter(0.2f));
            g.fillEllipse(juce::Rectangle<float>(4.2f, 4.2f).withCentre(tipPos));
        }

        // Calibrated 21-tick ring outside the arc channel: majors at 0/25/50/75/100 %.
        const auto useDefaultTicks = std::abs(startAngle - kDefaultRotaryStart) < 1.0e-4f
                                  && std::abs(endAngle - kDefaultRotaryEnd) < 1.0e-4f;
        const auto& tickDirs = defaultMacroTickDirs();
        const auto outer = radius - 1.5f;
        for (int i = 0; i < kMacroTickCount; ++i) {
            const auto t = static_cast<float>(i) / static_cast<float>(kMacroTickCount - 1);
            const auto dir = useDefaultTicks ? tickDirs[static_cast<std::size_t>(i)]
                                             : dirAt(startAngle + t * (endAngle - startAngle));
            const auto major = (i % 5) == 0;
            const auto lit = sliderPos > 0.0005f && t <= sliderPos + 0.001f;
            const auto inner = outer - (major ? 6.5f : 3.5f);
            g.setColour(lit ? (isYang ? palette.yang : palette.yin).withAlpha(major ? 0.98f : 0.78f)
                            : (major ? palette.textMuted.withAlpha(0.98f) : palette.hairlineStrong.withAlpha(0.95f)));
            g.drawLine({ centre + dir * inner, centre + dir * outer }, major ? 1.6f : 1.1f);
        }

        // Static non-rotating knob face (well, bezel, ceramic cap, 5 gradients, centre pin),
        // cached per side/scale/hover so dragging skips 7 CoreGraphics gradients and 11 ellipses.
        const auto wellRadius = arcRadius - 6.0f;
        const auto bezelRadius = wellRadius - 3.0f;
        const auto capRadius = bezelRadius - 4.0f;
        const auto well = juce::Rectangle<float>(wellRadius * 2.0f, wellRadius * 2.0f).withCentre(centre);
        const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);

        // Snap cache bounds to the target physical pixel grid so 1x, 1.5x and 2x blit 1:1 with zero shift.
        const auto scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto* topLevel = slider.getTopLevelComponent();
        const auto origin = topLevel != nullptr ? topLevel->getLocalPoint(&slider, juce::Point<int>(0, 0))
                                                : juce::Point<int>(0, 0);
        const auto ox = static_cast<float>(origin.x);
        const auto oy = static_cast<float>(origin.y);
        const auto physLeft = static_cast<int>(std::floor((ox + well.getX() - 4.0f) * scale));
        const auto physTop = static_cast<int>(std::floor((oy + well.getY() - 4.0f) * scale));
        const auto physRight = static_cast<int>(std::ceil((ox + well.getRight() + 5.0f) * scale));
        const auto physBottom = static_cast<int>(std::ceil((oy + well.getBottom() + 5.0f) * scale));
        const auto physW = juce::jmax(1, physRight - physLeft);
        const auto physH = juce::jmax(1, physBottom - physTop);
        const auto invScale = 1.0f / scale;
        const auto drawX = static_cast<float>(physLeft) * invScale - ox;
        const auto drawY = static_cast<float>(physTop) * invScale - oy;
        const auto drawW = static_cast<float>(physW) * invScale;
        const auto drawH = static_cast<float>(physH) * invScale;
        const auto relCentre = juce::Point<float>(centre.x - drawX, centre.y - drawY);

        auto& cache = macroDiscCaches[isYang ? 1u : 0u];
        const auto cacheHit = cache.image.isValid()
                           && cache.physW == physW && cache.physH == physH
                           && cache.hovered == hovered
                           && std::abs(cache.side - side) < 1.0e-3f
                           && std::abs(cache.relCentreX - relCentre.x) < 1.0e-3f
                           && std::abs(cache.relCentreY - relCentre.y) < 1.0e-3f;
        if (!cacheHit) {
            cache.image = juce::Image(juce::Image::ARGB, physW, physH, true);
            cache.physW = physW;
            cache.physH = physH;
            cache.side = side;
            cache.relCentreX = relCentre.x;
            cache.relCentreY = relCentre.y;
            cache.hovered = hovered;

            juce::Graphics cg(cache.image);
            cg.addTransform(juce::AffineTransform::scale(scale));
            const auto localWell = juce::Rectangle<float>(wellRadius * 2.0f, wellRadius * 2.0f).withCentre(relCentre);
            const auto localBezel = juce::Rectangle<float>(bezelRadius * 2.0f, bezelRadius * 2.0f).withCentre(relCentre);
            const auto localCap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(relCentre);

            // Recessed dial well with a single top-left cast shadow.
            cg.setColour(palette.surfaceWell);
            cg.fillEllipse(localWell);
            cg.setGradientFill(juce::ColourGradient(palette.shadow, localWell.getTopLeft(),
                                                    palette.hairlineStrong.withAlpha(0.35f), localWell.getBottomRight(), false));
            cg.drawEllipse(localWell.reduced(0.5f), 1.0f);

            // Machined stepped outer bezel skirt.
            cg.setColour(palette.shadow.withAlpha(0.6f));
            cg.fillEllipse(localBezel.translated(2.0f, 3.0f));
            cg.setGradientFill(juce::ColourGradient(hovered ? palette.controlHover : palette.controlTop,
                                                    localBezel.getTopLeft(), palette.control, localBezel.getBottomRight(), false));
            cg.fillEllipse(localBezel);
            cg.setColour(palette.hairlineStrong);
            cg.drawEllipse(localBezel.reduced(0.5f), 1.0f);

            // Ceramic cap: matte sumi for YIN, warm kiln porcelain for YANG; one 45-degree light.
            cg.setColour(palette.shadow.withAlpha(0.6f));
            cg.fillEllipse(localCap.translated(1.0f, 2.0f).expanded(1.0f));
            cg.setGradientFill(juce::ColourGradient(hovered && isYang ? capTop.brighter(0.05f) : capTop,
                                                    localCap.getTopLeft(), capBottom, localCap.getBottomRight(), false));
            cg.fillEllipse(localCap);
            cg.setGradientFill(juce::ColourGradient(rimLight.withAlpha(isYang ? 0.9f : 0.55f), localCap.getTopLeft(),
                                                    juce::Colours::transparentBlack, localCap.getBottomRight(), false));
            cg.drawEllipse(localCap.reduced(0.75f), 1.5f);
            cg.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, localCap.getTopLeft(),
                                                    rimShadow.withAlpha(0.55f), localCap.getBottomRight(), false));
            cg.drawEllipse(localCap.reduced(1.0f), 1.0f);
            cg.setGradientFill(juce::ColourGradient((isYang ? juce::Colours::white : palette.text).withAlpha(isYang ? 0.20f : 0.05f),
                                                    localCap.getTopLeft(),
                                                    juce::Colours::transparentBlack, relCentre, true));
            cg.fillEllipse(localCap.reduced(capRadius * 0.16f));

            // Small centre pin (inside pointerInner = 0.42 * capRadius, so never overlaps pointer).
            cg.setColour(isYang ? palette.porcelainPointer.withAlpha(0.20f) : palette.hairlineStrong);
            cg.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(relCentre));
            cg.setColour(isYang ? palette.porcelainPointer.withAlpha(0.85f) : palette.textMuted);
            cg.fillEllipse(juce::Rectangle<float>(2.0f, 2.0f).withCentre(relCentre));
        }

        // Restore full opacity: the tick loop above left an alpha < 1.0 on g.
        g.setOpacity(1.0f);
        g.drawImage(cache.image, juce::Rectangle<float>(drawX, drawY, drawW, drawH));

        // Recessed pointer channel on the cap.
        const auto pointerDir = dirAt(angle);
        const auto pointerInner = capRadius * 0.42f;
        const auto pointerOuter = capRadius - 4.0f;
        const auto pointerStart = centre + pointerDir * pointerInner;
        const auto pointerEnd = centre + pointerDir * pointerOuter;
        g.setColour((isYang ? palette.porcelainCapBottom.darker(0.25f) : palette.surfaceWell).withAlpha(isYang ? 0.55f : 1.0f));
        g.drawLine({ pointerStart, pointerEnd }, isYang ? 3.6f : 3.2f);
        g.setColour(pointer);
        g.drawLine({ pointerStart, pointerEnd }, isYang ? 2.2f : 2.0f);
        if (!isYang) {
            g.setColour(palette.yin.brighter(0.25f));
            g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(pointerEnd));
        }

        if (slider.hasKeyboardFocus(false)) {
            g.setColour(palette.text);
            g.drawEllipse(cap.expanded(2.5f), focusOutline);
        }
    } else {
        // Utility trim dial: same light grammar, bipolar from 12 o'clock when signed.
        const auto isOutput = slider.getComponentID() == yinyeng::params::kOutput;
        const auto trackWidth = 2.2f;
        const auto trackRadius = radius - 1.5f;
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(palette.meterTrack);
        g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(palette.hairline);
        g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto accent = isOutputDrive ? palette.yang : palette.text;
        if (isBipolar) {
            // OUTPUT tape region: a resting gilt segment from 12 o'clock to max, lit vivid when above 0 dB.
            if (isOutput) {
                juce::Path region;
                region.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, midAngle, endAngle, true);
                g.setColour(isOutputDrive ? palette.yang : palette.yang.withAlpha(0.28f));
                g.strokePath(region, juce::PathStrokeType(trackWidth + (isOutputDrive ? 0.4f : 0.0f),
                                                          juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            const auto topDir = dirAt(midAngle);
            g.setColour(palette.textMuted.withAlpha(0.85f));
            g.drawLine({ centre + topDir * (trackRadius - 2.0f), centre + topDir * (trackRadius + 2.0f) }, 1.2f);
            if (std::abs(sliderPos - 0.5f) > 0.002f) {
                juce::Path value;
                value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f,
                                    juce::jmin(midAngle, angle), juce::jmax(midAngle, angle), true);
                g.setColour(accent.withAlpha(isOutputDrive ? (hovered ? 1.0f : 0.94f) : (hovered ? 0.85f : 0.65f)));
                g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        } else if (sliderPos > 0.0005f) {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
            g.setColour(accent.withAlpha(hovered ? 0.85f : 0.65f));
            g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const auto capRadius = trackRadius - 4.0f;
        const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);
        g.setColour(palette.shadow.withAlpha(0.6f));
        g.fillEllipse(cap.translated(1.0f, 1.5f));
        g.setGradientFill(juce::ColourGradient(hovered ? palette.controlHover : palette.controlTop,
                                               cap.getTopLeft(), palette.control, cap.getBottomRight(), false));
        g.fillEllipse(cap);
        g.setGradientFill(juce::ColourGradient(palette.text.withAlpha(0.16f), cap.getTopLeft(),
                                               juce::Colours::transparentBlack, cap.getBottomRight(), false));
        g.drawEllipse(cap.reduced(0.5f), 1.0f);

        const auto dir = dirAt(angle);
        g.setColour(isOutputDrive ? palette.yang : palette.text);
        g.drawLine({ centre + dir * (capRadius * 0.25f), centre + dir * (capRadius * 0.80f) }, 2.0f);

        if (slider.hasKeyboardFocus(false)) {
            g.setColour(palette.text);
            g.drawEllipse(cap.expanded(1.0f), focusOutline);
        }
    }

    if (dimmed)
        g.endTransparencyLayer();
}

juce::Rectangle<float> YinYengLookAndFeel::toggleTextArea(const juce::ToggleButton& button) {
    // Match drawToggleButton: 1 px frame, 6 px side padding, 7 px lamp + 7 px gap.
    return button.getLocalBounds().toFloat().reduced(1.0f).reduced(6.0f, 0.0f).withTrimmedLeft(14.0f);
}

void YinYengLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool /*down*/) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const auto on = button.getToggleState();
    const auto& id = button.getComponentID();
    const auto passthrough = id == yinyeng::params::kBypass;
    const auto accent = id == yinyeng::params::kPunish ? palette.alert : palette.activeNeutral;
    const auto border = on ? (passthrough ? palette.yang : accent) : (highlighted ? palette.hairlineStrong : palette.hairline);

    // Hardware keycap with crisp 1 px border and a single 45-degree top-left highlight.
    if (on) {
        const auto fillTop = palette.control.interpolatedWith(accent, id == yinyeng::params::kPunish ? 0.22f : 0.13f);
        const auto fillBottom = palette.panel.interpolatedWith(accent, 0.07f);
        g.setGradientFill(juce::ColourGradient(fillTop, bounds.getTopLeft(), fillBottom, bounds.getBottomLeft(), false));
    } else {
        const auto top = highlighted ? palette.controlHover : palette.controlTop;
        g.setGradientFill(juce::ColourGradient(top, bounds.getTopLeft(), palette.control, bounds.getBottomLeft(), false));
    }
    g.fillRoundedRectangle(bounds, radiusMedium);
    g.setColour(border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radiusMedium, 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(2.0f), radiusMedium, 1.5f);
    }

    // Recessed circular indicator left of the centred label.
    const auto font = captionFont(metrics->button, true);
    const auto text = button.getButtonText();
    const auto textWidth = juce::GlyphArrangement::getStringWidth(font, text);
    const auto lampSize = 7.0f;
    const auto gap = 7.0f;
    const auto contentWidth = lampSize + gap + textWidth;
    const auto contentX = bounds.getCentreX() - contentWidth * 0.5f;
    const auto lampCentre = juce::Point<float>(contentX + lampSize * 0.5f, bounds.getCentreY());
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize).withCentre(lampCentre);
    g.setColour(palette.surfaceWell);
    g.fillEllipse(lamp.expanded(1.2f));
    g.setColour(on ? accent : palette.textMuted.withAlpha(0.32f));
    g.fillEllipse(lamp.reduced(0.6f));
    g.setColour(on ? palette.background.withAlpha(0.12f) : palette.hairline);
    g.drawEllipse(lamp.expanded(0.6f), 1.0f);

    g.setColour(on ? palette.text : palette.textMuted);
    g.setFont(font);
    const auto textArea = juce::Rectangle<float>(contentX + lampSize + gap, bounds.getY(), textWidth + 2.0f, bounds.getHeight());
    g.drawText(text, textArea.toNearestInt(), juce::Justification::centredLeft, false);
}

void YinYengLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box) {
    const auto edge = static_cast<int>(box.getProperties().getWithDefault("capsuleEdge", 0));
    const auto bounds = capsuleBounds({ 0, 0, width, height }, edge);
    const auto hovered = box.isMouseOver(true);
    const auto fillPath = capsulePath(bounds, radiusMedium, edge);
    if (box.isEnabled())
        g.setGradientFill(juce::ColourGradient(hovered ? palette.controlHover : palette.controlTop,
                                               bounds.getTopLeft(), palette.control, bounds.getBottomLeft(), false));
    else
        g.setColour(palette.panel);
    g.fillPath(fillPath);
    g.setColour(hovered ? palette.hairlineStrong : palette.hairline);
    g.strokePath(capsulePath(bounds.reduced(0.5f), radiusMedium, edge), juce::PathStrokeType(1.0f));
    if (box.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.strokePath(capsulePath(bounds.reduced(2.0f), radiusMedium, edge), juce::PathStrokeType(1.5f));
    }

    if (static_cast<bool>(box.getProperties().getWithDefault("presetModified", false))) {
        g.setColour(palette.yang);
        g.fillEllipse(juce::Rectangle<float>(4.5f, 4.5f).withCentre({ bounds.getRight() - 22.0f, bounds.getCentreY() }));
    }

    juce::Path arrow;
    const auto cx = bounds.getRight() - 12.0f;
    const auto cy = bounds.getCentreY();
    arrow.startNewSubPath(cx - 3.6f, cy - 1.8f);
    arrow.lineTo(cx, cy + 2.0f);
    arrow.lineTo(cx + 3.6f, cy - 1.8f);
    g.setColour(palette.textMuted);
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void YinYengLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    const auto modified = static_cast<bool>(box.getProperties().getWithDefault("presetModified", false));
    label.setBounds(10, 0, juce::jmax(1, box.getWidth() - (modified ? 38 : 26)), box.getHeight());
    label.setFont(captionFont(metrics->body, true));
    label.setJustificationType(juce::Justification::centredLeft);
}

void YinYengLookAndFeel::drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label) {
    // Draw at the label origin with muted text so placeholder contrast stays >= 4.5:1.
    g.setColour(palette.textMuted);
    g.setFont(label.getFont());
    g.drawFittedText(box.getTextWhenNothingSelected(), label.getBounds(),
                     label.getJustificationType(), 1);
}

juce::Slider::SliderLayout YinYengLookAndFeel::getSliderLayout(juce::Slider& slider) {
    // Keep the editable label alive across size changes.
    const auto macro = roleOf(slider) != macroNone;
    juce::Slider::SliderLayout layout;
    layout.sliderBounds = slider.getLocalBounds();
    layout.textBoxBounds = layout.sliderBounds.removeFromBottom(macro ? metrics->macroReadoutHeight : metrics->trimReadoutHeight)
                                               .reduced(macro ? space16 : 0, 0);
    return layout;
}

juce::Label* YinYengLookAndFeel::createSliderTextBox(juce::Slider& slider) {
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineWhenEditingColourId, roleTint(roleOf(slider), palette).withAlpha(0.7f));
    label->setColour(juce::Label::backgroundWhenEditingColourId, palette.control);
    label->setColour(juce::Label::textWhenEditingColourId, palette.text);
    label->setJustificationType(juce::Justification::centred);
    const auto role = roleOf(slider);
    label->setFont(captionFont(role == macroNone ? metrics->trim : metrics->value, true));
    label->setColour(juce::Label::textColourId, role == macroNone ? palette.text : roleTint(role, palette));
    return label;
}

juce::Font YinYengLookAndFeel::getLabelFont(juce::Label& label) {
    // Honour explicitly assigned fonts (value readouts) and only enforce a floor.
    auto font = label.getFont();
    if (font.getHeight() < metrics->caption)
        font.setHeight(metrics->caption);
    return font;
}

void YinYengLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool highlighted, bool down) {
    const auto edge = static_cast<int>(button.getProperties().getWithDefault("capsuleEdge", 0));
    const auto bounds = capsuleBounds(button.getLocalBounds(), edge);
    const auto path = capsulePath(bounds, radiusMedium, edge);
    if (button.isEnabled()) {
        const auto top = down ? palette.control : (highlighted ? palette.controlHover : palette.controlTop);
        const auto bottom = down ? palette.panel : palette.control;
        g.setGradientFill(juce::ColourGradient(top, bounds.getTopLeft(), bottom, bounds.getBottomLeft(), false));
    } else {
        g.setColour(palette.panel);
    }
    g.fillPath(path);
    g.setColour(highlighted && button.isEnabled() ? palette.hairlineStrong : palette.hairline);
    g.strokePath(capsulePath(bounds.reduced(0.5f), radiusMedium, edge), juce::PathStrokeType(1.0f));
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.strokePath(capsulePath(bounds.reduced(2.0f), radiusMedium, edge), juce::PathStrokeType(1.5f));
    }
}

void YinYengLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                        bool highlighted, bool down) {
    const auto role = button.getProperties().getWithDefault("iconRole", "").toString();
    const auto bounds = button.getLocalBounds().toFloat();
    const auto centre = bounds.getCentre();
    const auto enabled = button.isEnabled();
    const auto ink = palette.text.withAlpha(enabled ? (highlighted || down ? 1.0f : 0.90f) : 0.30f);

    if (role == "prev" || role == "next") {
        juce::Path chevron;
        const auto dx = role == "prev" ? 2.4f : -2.4f;
        chevron.startNewSubPath(centre.x + dx, centre.y - 4.4f);
        chevron.lineTo(centre.x - dx, centre.y);
        chevron.lineTo(centre.x + dx, centre.y + 4.4f);
        g.setColour(ink);
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        return;
    }
    if (role == "undo" || role == "redo") {
        const auto sign = role == "undo" ? 1.0f : -1.0f;
        juce::Path arrow;
        // Curved return arc + arrowhead, mirrored cleanly for redo.
        arrow.startNewSubPath(centre.x + sign * 5.0f, centre.y + 3.8f);
        arrow.cubicTo(centre.x + sign * 5.0f, centre.y - 3.6f,
                      centre.x - sign * 1.5f, centre.y - 3.8f,
                      centre.x - sign * 5.2f, centre.y - 0.8f);
        juce::Path head;
        head.startNewSubPath(centre.x - sign * 5.4f, centre.y - 4.8f);
        head.lineTo(centre.x - sign * 5.5f, centre.y - 0.6f);
        head.lineTo(centre.x - sign * 1.4f, centre.y - 0.4f);
        g.setColour(ink);
        g.strokePath(arrow, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath(head, juce::PathStrokeType(1.45f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        return;
    }
    if (role == "ab") {
        const auto isB = button.getToggleState();
        const auto font = captionFont(metrics->button, true);
        g.setFont(font);
        const auto inner = bounds.reduced(5.0f, 3.0f);
        const auto halfW = inner.getWidth() * 0.42f;
        const auto aBox = juce::Rectangle<float>(inner.getX(), inner.getY(), halfW, inner.getHeight());
        const auto bBox = juce::Rectangle<float>(inner.getRight() - halfW, inner.getY(), halfW, inner.getHeight());
        g.setColour(palette.textMuted.withAlpha(0.45f));
        g.drawText("/", inner, juce::Justification::centred, false);
        g.setColour(isB ? palette.textMuted.withAlpha(0.45f) : palette.text);
        g.drawText("A", aBox, juce::Justification::centred, false);
        g.setColour(isB ? palette.text : palette.textMuted.withAlpha(0.45f));
        g.drawText("B", bBox, juce::Justification::centred, false);
        const auto activeBox = isB ? bBox : aBox;
        const auto underlineY = juce::jmin(inner.getBottom() - 4.0f,
                                           inner.getCentreY() + font.getDescent() + 3.0f);
        g.setColour(isB ? palette.yang : palette.activeNeutral);
        g.fillRoundedRectangle(activeBox.getCentreX() - 4.5f, underlineY, 9.0f, 2.0f, 1.0f);
        return;
    }
    if (role == "abCopy") {
        juce::Path icon;
        // Origin tick + rightward transfer arrow.
        icon.startNewSubPath(centre.x - 5.2f, centre.y - 3.6f);
        icon.lineTo(centre.x - 5.2f, centre.y + 3.6f);
        icon.startNewSubPath(centre.x - 3.2f, centre.y);
        icon.lineTo(centre.x + 5.2f, centre.y);
        icon.startNewSubPath(centre.x + 2.0f, centre.y - 3.2f);
        icon.lineTo(centre.x + 5.2f, centre.y);
        icon.lineTo(centre.x + 2.0f, centre.y + 3.2f);
        g.setColour(enabled ? (highlighted || down ? palette.text : palette.textMuted) : palette.textMuted.withAlpha(0.30f));
        g.strokePath(icon, juce::PathStrokeType(1.45f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        return;
    }

    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour(enabled ? (button.getToggleState() ? findColour(juce::TextButton::textColourOnId)
                                                   : findColour(juce::TextButton::textColourOffId))
                        : palette.textMuted.withAlpha(0.45f));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(2, 0), juce::Justification::centred, 1);
}

juce::Font YinYengLookAndFeel::getTextButtonFont(juce::TextButton&, int) {
    return captionFont(metrics->button, true);
}

juce::Font YinYengLookAndFeel::getPopupMenuFont() {
    return captionFont(metrics->body);
}

void YinYengLookAndFeel::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                                    const juce::String& sectionName) {
    // JUCE's version calls boldened(), which drops a bundled typeface for a system one; the layout is its own.
    g.setFont(captionFont(metrics->button, true));
    g.setColour(findColour(juce::PopupMenu::headerTextColourId));
    g.drawFittedText(sectionName, area.getX() + 12, area.getY(), area.getWidth() - 16,
                     static_cast<int>(static_cast<float>(area.getHeight()) * 0.8f), juce::Justification::bottomLeft, 1);
}

juce::Font YinYengLookAndFeel::getAlertWindowTitleFont() {
    return captionFont(metrics->title, true);
}

juce::Font YinYengLookAndFeel::getAlertWindowMessageFont() {
    return captionFont(metrics->body, false);
}

juce::Font YinYengLookAndFeel::getAlertWindowFont() {
    return captionFont(metrics->body, false);
}

void YinYengLookAndFeel::drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) {
    const auto wf = static_cast<float>(w);
    const auto hf = static_cast<float>(h);
    g.setColour(isMouseOver || isMouseDragging ? palette.textMuted : palette.hairlineStrong);
    for (const auto offset : { 4.0f, 8.0f })
        g.drawLine(wf - offset, hf - 2.0f, wf - 2.0f, hf - offset, 1.0f);
}

juce::Font YinYengLookAndFeel::captionFont(float size, bool bold) const {
    const auto face = bold ? semiBoldFace : mediumFace;
    const auto font = barlowFont(face, size);
    return font.withExtraKerningFactor(size <= metrics->caption ? 0.03f : 0.0f);
}

juce::Font YinYengLookAndFeel::wordmarkFont(float size) const {
    return minchoFont(wordmarkFace, size);
}
