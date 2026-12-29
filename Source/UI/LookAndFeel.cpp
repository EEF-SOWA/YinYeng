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
    const auto hovered = slider.isEnabled() && slider.isMouseOverOrDragging(true);
    const auto tint = roleTint(role, palette);
    const auto centre = bounds.getCentre();
    const auto radius = side * 0.5f - 1.5f;
    const auto dialRadius = radius - (isMacro ? 6.0f : 4.5f);
    const auto trackWidth = isMacro ? 2.4f : 2.0f;
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);

    // Fade the finished knob as one layer so track and pointer dim together.
    const auto dimmed = !slider.isEnabled();
    if (dimmed)
        g.beginTransparencyLayer(0.55f);

    const auto trackRadius = radius - trackWidth * 0.5f;
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(role == macroYang ? palette.yangTrack : palette.yinTrack);
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (sliderPos > 0.0005f) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
        g.setColour(tint.withAlpha(hovered ? 1.0f : 0.85f));
        g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Flat cap with one lit hairline and a single pointer line.
    const auto cap = juce::Rectangle<float>(dialRadius * 2.0f, dialRadius * 2.0f).withCentre(centre);
    g.setColour(hovered ? palette.controlHover : palette.control);
    g.fillEllipse(cap);
    g.setColour(slider.hasKeyboardFocus(false) ? palette.text : palette.hairlineStrong);
    g.drawEllipse(cap.reduced(0.5f), slider.hasKeyboardFocus(false) ? focusOutline : 1.0f);

    const auto pointerDirection = juce::Point<float>(std::sin(angle), -std::cos(angle));
    const auto pointerStart = centre + pointerDirection * (dialRadius * (isMacro ? 0.24f : 0.16f));
    const auto pointerEnd = centre + pointerDirection * (dialRadius * (isMacro ? 0.80f : 0.72f));
    g.setColour(tint);
    g.drawLine({ pointerStart, pointerEnd }, isMacro ? 2.4f : 1.8f);
    g.fillEllipse(juce::Rectangle<float>(isMacro ? 4.0f : 3.0f, isMacro ? 4.0f : 3.0f).withCentre(centre));
    g.setColour(palette.background);
    g.fillEllipse(juce::Rectangle<float>(isMacro ? 1.6f : 1.0f, isMacro ? 1.6f : 1.0f).withCentre(centre));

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

    g.setColour(on ? accent.withAlpha(0.16f) : (highlighted ? palette.controlHover : palette.control));
    g.fillRoundedRectangle(bounds, radiusMedium);
    g.setColour(on ? accent.withAlpha(0.85f) : (highlighted ? palette.hairlineStrong : palette.hairline));
    g.drawRoundedRectangle(bounds, radiusMedium, 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.0f), radiusMedium, focusOutline);
    }

    // Square lamp and caption are centred together, so wide segmented toggles stay balanced.
    const auto font = captionFont(textCaption, true);
    const auto text = button.getButtonText();
    const auto textWidth = juce::GlyphArrangement::getStringWidth(font, text);
    const auto lampSize = 7.0f;
    const auto gap = 7.0f;
    const auto contentWidth = lampSize + gap + textWidth;
    const auto contentX = bounds.getCentreX() - contentWidth * 0.5f;
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize)
                          .withCentre({ contentX + lampSize * 0.5f, bounds.getCentreY() });
    if (on) {
        g.setColour(accent);
        g.fillRoundedRectangle(lamp, 1.5f);
    } else {
        g.setColour(palette.textMuted.withAlpha(0.7f));
        g.drawRoundedRectangle(lamp.reduced(0.5f), 1.5f, 1.2f);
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
    g.setColour(box.isEnabled() ? (hovered ? palette.controlHover : palette.control) : palette.panel);
    g.fillRoundedRectangle(bounds, radiusMedium);
    g.setColour(hovered ? palette.hairlineStrong : palette.hairline);
    g.drawRoundedRectangle(bounds, radiusMedium, 1.0f);
    if (box.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.0f), radiusMedium, focusOutline);
    }

    juce::Path arrow;
    const auto cx = bounds.getRight() - 14.0f;
    const auto cy = bounds.getCentreY();
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.5f);
    arrow.lineTo(cx + 4.0f, cy - 2.0f);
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
    g.setColour(button.isEnabled() ? (down ? palette.controlHover : (highlighted ? palette.controlHover : palette.control))
                                   : palette.panel);
    g.fillRoundedRectangle(bounds, radiusMedium);
    g.setColour(highlighted ? palette.hairlineStrong : palette.hairline);
    g.drawRoundedRectangle(bounds, radiusMedium, 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.text);
        g.drawRoundedRectangle(bounds.reduced(1.0f), radiusMedium, focusOutline);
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

juce::Font YinYengLookAndFeel::captionFont(float size, bool bold) const {
    const auto face = bold ? semiBoldFace : mediumFace;
    const auto font = barlowFont(face, juce::jmax(textCaption, size));
    return font.withExtraKerningFactor(size <= textCaption ? 0.06f : 0.0f);
}

juce::Font YinYengLookAndFeel::wordmarkFont(float size) const {
    return minchoFont(wordmarkFace, size);
}
