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
} // namespace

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
}

void YinYengLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle,
                                          juce::Slider& slider) {
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto side = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto role = roleOf(slider);
    if (role == macroYang && linkedYangPosition >= 0.0f)
        sliderPos = linkedYangPosition;
    const auto isMacro = (role != macroNone);
    const auto isBipolar = !isMacro && slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto hovered = slider.isEnabled() && slider.isMouseOverOrDragging(true);
    const auto isOutputDrive = slider.getComponentID() == yinyeng::params::kOutput && sliderPos > 0.501f;
    const auto tint = isOutputDrive ? palette.yang : roleTint(role, palette);
    const auto centre = bounds.getCentre();
    const auto radius = side * 0.5f - 1.5f;
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto midAngle = 0.5f * (startAngle + endAngle);

    // Fade the finished knob as one layer so ticks, arc, bezel and cap dim together.
    const auto dimmed = !slider.isEnabled();
    if (dimmed)
        g.beginTransparencyLayer(0.55f);

    if (isMacro) {
        // Outer calibrated tick scale: 21 steps (every 5%), majors at 0/25/50/75/100%.
        const auto outerTick = radius - 1.0f;
        const auto minorInner = outerTick - 4.0f;
        const auto majorInner = outerTick - 6.5f;
        constexpr int tickCount = 21;
        for (int i = 0; i < tickCount; ++i) {
            const auto t = static_cast<float>(i) / static_cast<float>(tickCount - 1);
            const auto tickAngle = startAngle + t * (endAngle - startAngle);
            const auto dir = juce::Point<float>(std::sin(tickAngle), -std::cos(tickAngle));
            const auto major = (i % 5) == 0;
            const auto lit = sliderPos > 0.0005f && t <= sliderPos + 0.001f;
            const auto inner = major ? majorInner : minorInner;
            g.setColour(lit ? tint.withAlpha(major ? 0.92f : 0.68f)
                            : (major ? palette.textMuted.withAlpha(0.58f) : palette.hairlineStrong.withAlpha(0.58f)));
            g.drawLine({ centre + dir * inner, centre + dir * outerTick }, major ? 1.4f : 1.0f);
        }

        // Recessed luminous value arc channel.
        const auto arcRadius = radius - 12.5f;
        const auto trackWidth = 3.2f;
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(palette.surfaceWell);
        g.strokePath(track, juce::PathStrokeType(trackWidth + 2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(role == macroYang ? palette.yangTrack : palette.yinTrack);
        g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (sliderPos > 0.0005f) {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            g.setColour(tint.withAlpha(hovered ? 0.22f : 0.16f));
            g.strokePath(value, juce::PathStrokeType(trackWidth + 5.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(tint.withAlpha(hovered ? 1.0f : 0.92f));
            g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto tipPos = centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * arcRadius;
            g.setColour(tint.brighter(0.4f));
            g.fillEllipse(juce::Rectangle<float>(4.2f, 4.2f).withCentre(tipPos));
        }

        // Deep recessed dial well and 45-degree bottom-right cast shadow.
        const auto wellRadius = arcRadius - 5.5f;
        const auto well = juce::Rectangle<float>(wellRadius * 2.0f, wellRadius * 2.0f).withCentre(centre);
        g.setColour(palette.surfaceWell);
        g.fillEllipse(well);
        g.setGradientFill(juce::ColourGradient(palette.shadow, well.getTopLeft(),
                                               palette.hairlineStrong.withAlpha(0.28f), well.getBottomRight(), false));
        g.drawEllipse(well.reduced(0.5f), 1.0f);

        const auto capRadius = wellRadius - 3.5f;
        const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);
        g.setColour(palette.shadow.withAlpha(0.55f));
        g.fillEllipse(cap.translated(2.5f, 3.5f));

        // Machined dark anodized outer bevel skirt (single 45-degree top-left light).
        const auto skirtTop = hovered ? palette.controlTop.brighter(0.10f) : palette.controlTop.brighter(0.05f);
        const auto skirtBottom = palette.background.brighter(0.03f);
        g.setGradientFill(juce::ColourGradient(skirtTop, cap.getTopLeft(), skirtBottom, cap.getBottomRight(), false));
        g.fillEllipse(cap);

        // Inner satin crown face with chamfer catchlight.
        const auto crownRadius = capRadius * 0.87f;
        const auto crown = juce::Rectangle<float>(crownRadius * 2.0f, crownRadius * 2.0f).withCentre(centre);
        const auto crownTop = hovered ? palette.controlHover : palette.controlTop.darker(0.10f);
        const auto crownBottom = palette.panel.darker(0.05f);
        g.setGradientFill(juce::ColourGradient(crownTop, crown.getTopLeft(), crownBottom, crown.getBottomRight(), false));
        g.fillEllipse(crown);

        g.setGradientFill(juce::ColourGradient(juce::Colour(0x40ffffff), cap.getTopLeft(),
                                               juce::Colours::transparentWhite, cap.getBottomRight(), false));
        g.drawEllipse(cap.reduced(0.6f), 1.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x22ffffff), crown.getTopLeft(),
                                               palette.shadow.withAlpha(0.45f), crown.getBottomRight(), false));
        g.drawEllipse(crown.reduced(0.5f), 1.0f);

        // Subtle machined concentric detail ring and recessed centre hub.
        const auto ringRadius = crownRadius * 0.62f;
        g.setColour(juce::Colour(0x12ffffff));
        g.drawEllipse(juce::Rectangle<float>(ringRadius * 2.0f, ringRadius * 2.0f).withCentre(centre), 1.0f);

        const auto hubRadius = crownRadius * 0.21f;
        const auto hub = juce::Rectangle<float>(hubRadius * 2.0f, hubRadius * 2.0f).withCentre(centre);
        g.setGradientFill(juce::ColourGradient(palette.panel.darker(0.15f), hub.getTopLeft(),
                                               palette.controlTop.darker(0.08f), hub.getBottomRight(), false));
        g.fillEllipse(hub);
        g.setColour(palette.hairline);
        g.drawEllipse(hub.reduced(0.5f), 1.0f);
        g.setColour(tint.withAlpha(0.65f));
        g.fillEllipse(juce::Rectangle<float>(3.4f, 3.4f).withCentre(centre));

        // Sculpted recessed pointer notch with subtle outer halo and luminous indicator bar.
        const auto dir = juce::Point<float>(std::sin(angle), -std::cos(angle));
        const auto ptrStart = centre + dir * (hubRadius + 5.0f);
        const auto ptrEnd = centre + dir * (crownRadius - 4.0f);
        g.setColour(tint.withAlpha(0.16f));
        g.drawLine({ ptrStart, ptrEnd }, 7.0f);
        g.setColour(palette.surfaceWell);
        g.drawLine({ ptrStart, ptrEnd }, 4.8f);
        g.setColour(tint);
        g.drawLine({ ptrStart, ptrEnd }, 2.6f);
        g.setColour(tint.brighter(0.45f));
        g.fillEllipse(juce::Rectangle<float>(2.8f, 2.8f).withCentre(ptrEnd));

        if (slider.hasKeyboardFocus(false)) {
            g.setColour(palette.text);
            g.drawEllipse(cap.expanded(1.5f), focusOutline);
        }
    } else {
        // Utility trim dial: same machined cap + 45-degree light grammar, bipolar from 12 o'clock when signed.
        const auto trackWidth = 2.2f;
        const auto trackRadius = radius - 1.5f;
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(palette.surfaceWell);
        g.strokePath(track, juce::PathStrokeType(trackWidth + 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(palette.hairline);
        g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto arcAlpha = isOutputDrive ? (hovered ? 1.0f : 0.90f) : (hovered ? 0.85f : 0.58f);
        if (isBipolar) {
            const auto topDir = juce::Point<float>(std::sin(midAngle), -std::cos(midAngle));
            g.setColour(palette.textMuted.withAlpha(0.75f));
            g.drawLine({ centre + topDir * (trackRadius - 2.0f), centre + topDir * (trackRadius + 2.0f) }, 1.2f);
            if (std::abs(sliderPos - 0.5f) > 0.002f) {
                juce::Path value;
                value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f,
                                    juce::jmin(midAngle, angle), juce::jmax(midAngle, angle), true);
                g.setColour(tint.withAlpha(arcAlpha));
                g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        } else if (sliderPos > 0.0005f) {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
            g.setColour(tint.withAlpha(arcAlpha));
            g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const auto capRadius = trackRadius - 4.2f;
        const auto cap = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);
        g.setColour(palette.shadow.withAlpha(0.55f));
        g.fillEllipse(cap.translated(1.0f, 1.5f));
        g.setGradientFill(juce::ColourGradient(hovered ? palette.controlHover : palette.controlTop,
                                               cap.getTopLeft(), palette.panel, cap.getBottomRight(), false));
        g.fillEllipse(cap);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x36ffffff), cap.getTopLeft(),
                                               juce::Colours::transparentWhite, cap.getBottomRight(), false));
        g.drawEllipse(cap.reduced(0.5f), 1.0f);

        const auto dir = juce::Point<float>(std::sin(angle), -std::cos(angle));
        g.setColour(tint);
        g.drawLine({ centre + dir * (capRadius * 0.22f), centre + dir * (capRadius * 0.78f) }, 2.0f);

        if (slider.hasKeyboardFocus(false)) {
            g.setColour(palette.text);
            g.drawEllipse(cap.expanded(1.0f), focusOutline);
        }
    }

    if (dimmed)
        g.endTransparencyLayer();
}

juce::Rectangle<float> YinYengLookAndFeel::toggleTextArea(const juce::ToggleButton& button) {
    return button.getLocalBounds().toFloat().reduced(1.0f).reduced(12.0f, 0.0f);
}

void YinYengLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool /*down*/) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const auto on = button.getToggleState();
    const auto& id = button.getComponentID();
    const auto accent = id == yinyeng::params::kPunish
        ? palette.alert
        : (id == yinyeng::params::kBypass ? palette.yang : palette.yin);

    // Machined dark hardware keycap with single 45-degree top-left highlight.
    if (on) {
        const auto fillTop = palette.control.interpolatedWith(accent, 0.18f);
        const auto fillBottom = palette.panel.interpolatedWith(accent, 0.10f);
        g.setGradientFill(juce::ColourGradient(fillTop, bounds.getTopLeft(), fillBottom, bounds.getBottomLeft(), false));
    } else {
        const auto top = highlighted ? palette.controlHover : palette.controlTop.darker(0.08f);
        g.setGradientFill(juce::ColourGradient(top, bounds.getTopLeft(), palette.control.darker(0.08f), bounds.getBottomLeft(), false));
    }
    g.fillRoundedRectangle(bounds, radiusMedium);

    // Crisp top-edge catchlight on unpressed keys.
    if (!on) {
        g.setColour(juce::Colour(0x16ffffff));
        g.drawHorizontalLine(static_cast<int>(bounds.getY()) + 1, bounds.getX() + radiusMedium, bounds.getRight() - radiusMedium);
    }

    g.setColour(on ? accent.withAlpha(0.78f) : (highlighted ? palette.hairlineStrong : palette.hairline));
    g.drawRoundedRectangle(bounds.reduced(0.5f), radiusMedium, 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.5f), radiusMedium, focusOutline);
    }

    // Recessed circular hardware LED jewel + centred label.
    const auto font = captionFont(textCaption, true);
    const auto text = button.getButtonText();
    const auto textWidth = juce::GlyphArrangement::getStringWidth(font, text);
    const auto lampSize = 6.5f;
    const auto gap = 8.0f;
    const auto contentWidth = lampSize + gap + textWidth;
    const auto contentX = bounds.getCentreX() - contentWidth * 0.5f;
    const auto lampCentre = juce::Point<float>(contentX + lampSize * 0.5f, bounds.getCentreY());
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize).withCentre(lampCentre);

    if (on) {
        juce::ColourGradient bloom(accent.withAlpha(0.42f), lampCentre.x, lampCentre.y,
                                   accent.withAlpha(0.0f), lampCentre.x + lampSize * 1.4f, lampCentre.y, true);
        g.setGradientFill(bloom);
        g.fillEllipse(juce::Rectangle<float>(lampSize * 2.8f, lampSize * 2.8f).withCentre(lampCentre));
        g.setColour(accent);
        g.fillEllipse(lamp);
        g.setColour(juce::Colours::white.withAlpha(0.65f));
        g.fillEllipse(juce::Rectangle<float>(2.0f, 2.0f).withCentre(lampCentre.translated(-1.0f, -1.0f)));
    } else {
        // Recessed unlit LED lens with subtle dark bezel and faint dormant tint.
        g.setColour(palette.surfaceWell);
        g.fillEllipse(lamp);
        g.setColour(accent.withAlpha(0.18f));
        g.fillEllipse(lamp.reduced(1.5f));
        g.setColour(palette.hairline);
        g.drawEllipse(lamp.reduced(0.4f), 1.0f);
    }

    const auto textArea = juce::Rectangle<float>(contentX + lampSize + gap, bounds.getY(),
                                                 textWidth + 2.0f, bounds.getHeight());
    g.setColour(on ? palette.text : palette.textMuted);
    g.setFont(font);
    if (toggleTextArea(button).getWidth() >= 24.0f)
        g.drawFittedText(text, textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void YinYengLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box) {
    const auto bounds = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(1.0f);
    const auto hovered = box.isMouseOver(true);
    if (box.isEnabled()) {
        const auto top = hovered ? palette.controlHover : palette.controlTop.darker(0.10f);
        g.setGradientFill(juce::ColourGradient(top, bounds.getTopLeft(), palette.control.darker(0.08f), bounds.getBottomLeft(), false));
    } else {
        g.setColour(palette.panel);
    }
    g.fillRoundedRectangle(bounds, radiusMedium);
    if (box.isEnabled()) {
        g.setColour(juce::Colour(0x14ffffff));
        g.drawHorizontalLine(static_cast<int>(bounds.getY()) + 1, bounds.getX() + radiusMedium, bounds.getRight() - radiusMedium);
    }
    g.setColour(hovered ? palette.hairlineStrong : palette.hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radiusMedium, 1.0f);
    if (box.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.5f), radiusMedium, focusOutline);
    }

    juce::Path arrow;
    const auto cx = bounds.getRight() - 14.0f;
    const auto cy = bounds.getCentreY();
    arrow.startNewSubPath(cx - 3.8f, cy - 1.8f);
    arrow.lineTo(cx, cy + 2.2f);
    arrow.lineTo(cx + 3.8f, cy - 1.8f);
    g.setColour(palette.textMuted);
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
}

void YinYengLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(12, 0, box.getWidth() - 32, box.getHeight());
    label.setFont(captionFont(textBody));
    label.setJustificationType(juce::Justification::centredLeft);
}

void YinYengLookAndFeel::drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label) {
    // JUCE draws this at the box origin, which would misalign it with a selected item.
    juce::Graphics::ScopedSaveState state(g);
    g.setOrigin(label.getPosition());
    juce::LookAndFeel_V4::drawComboBoxTextWhenNothingSelected(g, box, label);
}

juce::Label* YinYengLookAndFeel::createSliderTextBox(juce::Slider& slider) {
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineWhenEditingColourId, roleTint(roleOf(slider), palette).withAlpha(0.7f));
    label->setColour(juce::Label::backgroundWhenEditingColourId, palette.panel);
    label->setColour(juce::Label::textWhenEditingColourId, palette.text);
    label->setJustificationType(juce::Justification::centred);
    const auto role = roleOf(slider);
    label->setFont(captionFont(role == macroNone ? textBody : textValue, true));
    if (role != macroNone) {
        label->setColour(juce::Label::textColourId, roleTint(role, palette));
        label->setAlpha(0.0f);
    } else {
        label->setColour(juce::Label::textColourId, palette.text);
    }
    return label;
}

juce::Font YinYengLookAndFeel::getLabelFont(juce::Label& label) {
    // Honour explicitly assigned fonts (value readouts) and only enforce a floor.
    auto font = label.getFont();
    if (font.getHeight() < textCaption)
        font.setHeight(textCaption);
    return font;
}

void YinYengLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool highlighted, bool down) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    if (button.isEnabled()) {
        const auto top = down ? palette.control : (highlighted ? palette.controlHover : palette.controlTop.darker(0.08f));
        const auto bottom = down ? palette.panel : palette.control.darker(0.08f);
        g.setGradientFill(juce::ColourGradient(top, bounds.getTopLeft(), bottom, bounds.getBottomLeft(), false));
    } else {
        g.setColour(palette.panel);
    }
    g.fillRoundedRectangle(bounds, radiusMedium);
    if (!down && button.isEnabled()) {
        g.setColour(juce::Colour(0x16ffffff));
        g.drawHorizontalLine(static_cast<int>(bounds.getY()) + 1, bounds.getX() + radiusMedium, bounds.getRight() - radiusMedium);
    }
    g.setColour(highlighted ? palette.hairlineStrong : palette.hairline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radiusMedium, 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.5f), radiusMedium, focusOutline);
    }
}

juce::Font YinYengLookAndFeel::getTextButtonFont(juce::TextButton&, int) {
    return captionFont(textCaption, true);
}

juce::Font YinYengLookAndFeel::getPopupMenuFont() {
    return captionFont(textBody);
}

void YinYengLookAndFeel::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                                    const juce::String& sectionName) {
    // JUCE's version calls boldened(), which drops a bundled typeface for a system one; the layout is its own.
    g.setFont(captionFont(textCaption, true));
    g.setColour(findColour(juce::PopupMenu::headerTextColourId));
    g.drawFittedText(sectionName, area.getX() + 12, area.getY(), area.getWidth() - 16,
                     static_cast<int>(static_cast<float>(area.getHeight()) * 0.8f), juce::Justification::bottomLeft, 1);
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
    const auto font = barlowFont(face, juce::jmax(textCaption, size));
    return font.withExtraKerningFactor(size <= textCaption ? 0.06f : 0.0f);
}

juce::Font YinYengLookAndFeel::wordmarkFont(float size) const {
    return minchoFont(wordmarkFace, size);
}
