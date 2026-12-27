#include "LookAndFeel.h"
#include "Drawing.h"
#include "ParameterIds.h"
#include "Tokens.h"
#include "YinYengFonts.h"

#include <cmath>

using namespace yinyeng::ui;
using namespace yinyeng::ui::tokens;

namespace {
juce::Colour roleTint(int role, const YinYengPalette& palette) {
    if (role == YinYengLookAndFeel::macroYin)
        return palette.yinTint;
    if (role == YinYengLookAndFeel::macroYang)
        return palette.yangTint;
    return palette.porcelain.withAlpha(0.85f);
}

int roleOf(const juce::Slider& slider) {
    return static_cast<int>(slider.getProperties().getWithDefault("macroRole", 0));
}

juce::Font houseFont(const juce::Typeface::Ptr& face, float size) {
    // Shippori's line box is 1.45 em, so text would shrink by a third; its own 0.88/0.12 em box keeps the size.
    return juce::Font(juce::FontOptions(face).withHeight(size).withAscentOverride(0.88f).withDescentOverride(0.12f));
}
} // namespace

YinYengLookAndFeel::YinYengLookAndFeel()
    : regularFace(juce::Typeface::createSystemTypefaceFor(YinYengFonts::ShipporiMinchoRegular_ttf,
                                                          YinYengFonts::ShipporiMinchoRegular_ttfSize)),
      semiBoldFace(juce::Typeface::createSystemTypefaceFor(YinYengFonts::ShipporiMinchoSemiBold_ttf,
                                                           YinYengFonts::ShipporiMinchoSemiBold_ttfSize)) {
    applyPalette();
}

void YinYengLookAndFeel::setSkin(Skin requestedSkin) {
    if (skin == requestedSkin)
        return;
    skin = requestedSkin;
    applyPalette();
}

void YinYengLookAndFeel::applyPalette() {
    palette = paletteFor(skin);
    setColour(juce::ResizableWindow::backgroundColourId, palette.backdropBottom);
    setColour(juce::Label::textColourId, palette.porcelain);
    setColour(juce::Slider::textBoxTextColourId, palette.porcelain);
    setColour(juce::Slider::textBoxHighlightColourId, palette.yinTint.withAlpha(0.35f));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ComboBox::textColourId, palette.porcelain);
    setColour(juce::ComboBox::backgroundColourId, palette.slate);
    setColour(juce::ComboBox::outlineColourId, palette.hairline);
    setColour(juce::ComboBox::arrowColourId, palette.muted);
    setColour(juce::PopupMenu::backgroundColourId, palette.slate);
    setColour(juce::PopupMenu::textColourId, palette.porcelain);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, palette.yinTint.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, palette.porcelain);
    setColour(juce::PopupMenu::headerTextColourId, palette.muted);
    setColour(juce::TooltipWindow::backgroundColourId, palette.slate);
    setColour(juce::TooltipWindow::textColourId, palette.porcelain);
    setColour(juce::TooltipWindow::outlineColourId, palette.hairline);
    setColour(juce::ToggleButton::textColourId, palette.porcelain);
    setColour(juce::TextButton::buttonColourId, palette.slate.darker(0.12f));
    setColour(juce::TextButton::textColourOffId, palette.porcelain);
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
    const auto isSmall = !isMacro || (side < 90.0f);

    // Keep dial compact enough for outer shadow and glow while maximizing body size.
    const auto dialMargin = juce::jmax(2.0f, side * 0.025f);
    const auto dial = juce::Rectangle<float>(side, side).withCentre(bounds.getCentre()).reduced(dialMargin);
    const auto centre = dial.getCentre();
    const auto radius = dial.getWidth() * 0.5f;
    const auto hovered = slider.isEnabled() && slider.isMouseOverOrDragging(true);
    const auto tint = roleTint(role, palette);
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto trackWidth = isSmall ? juce::jmax(2.2f, radius * 0.080f) : juce::jmax(2.8f, radius * 0.065f);

    // Fade the finished knob as one layer; per-part alpha would let the track and shadows show through.
    const auto dimmed = !slider.isEnabled();
    if (dimmed)
        g.beginTransparencyLayer(0.55f);

    const auto trackRadius = radius - trackWidth * 0.70f;
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(role == macroYang ? palette.yangTrack : palette.yinTrack);
    g.strokePath(track, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (sliderPos > 0.0005f) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, startAngle, angle, true);
        g.setColour(tint.withAlpha(hovered ? 0.42f : 0.24f));
        g.strokePath(value, juce::PathStrokeType(trackWidth * 2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(tint);
        g.strokePath(value, juce::PathStrokeType(trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Harmonic tick ring on panel around macro knobs.
    if (isMacro) {
        const auto ticks = 16;
        const auto tickOuter = trackRadius - trackWidth * 0.80f;
        for (int i = 0; i <= ticks; ++i) {
            const auto proportion = static_cast<float>(i) / static_cast<float>(ticks);
            const auto tickAngle = startAngle + proportion * (endAngle - startAngle);
            const auto emphasised = (role == macroYin) ? (i % 2 == 1) : (i % 2 == 0);
            const auto tickInner = tickOuter - (emphasised ? radius * 0.055f : radius * 0.035f);
            const juce::Point<float> a(centre.x + std::sin(tickAngle) * tickOuter,
                                       centre.y - std::cos(tickAngle) * tickOuter);
            const juce::Point<float> b(centre.x + std::sin(tickAngle) * tickInner,
                                       centre.y - std::cos(tickAngle) * tickInner);
            const auto dormant = role == macroYang ? palette.ink : palette.porcelain;
            g.setColour(emphasised ? tint.withAlpha(proportion <= sliderPos ? 0.95f : 0.35f)
                                   : dormant.withAlpha(proportion <= sliderPos ? 0.45f : 0.16f));
            g.drawLine({ a, b }, emphasised ? 1.5f : 1.0f);
        }
    }

    // Knob body: shaded per pixel once per size and skin, then reused.
    const auto capRadius = knobRadii(radius, isMacro).cap;
    const auto scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto pixels = juce::roundToInt(dial.getWidth() * scale);
    auto& material = knobMaterials[static_cast<std::size_t>(role)];
    if (!material.body.isValid() || material.pixels != pixels || material.skin != skin)
        material = { renderKnobBody(pixels, role, palette), pixels, skin };
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.setOpacity(1.0f); // drawImage inherits the alpha of the last colour (the tick ring)
    g.drawImage(material.body, dial);

    // Taiji-fragment wash on cap face.
    if (role == macroYin || role == macroYang) {
        const auto comma = buildYinComma(capRadius);
        const auto commaTransform = (role == macroYang)
            ? juce::AffineTransform::scale(-1.0f, 1.0f).translated(centre)
            : juce::AffineTransform::translation(centre);
        g.setColour(tint.withAlpha(0.04f + 0.16f * sliderPos));
        g.fillPath(comma, commaTransform);
    }

    if (isMacro) {
        const auto eyeOffset = juce::Point<float>(0.0f, -capRadius * 0.35f).rotatedAboutOrigin(angle * 0.18f);
        const auto eyeRadius = capRadius * 0.11f;
        const auto eye = juce::Rectangle<float>(eyeRadius * 2.0f, eyeRadius * 2.0f).withCentre(centre + eyeOffset);
        g.setColour(palette.ink.withAlpha(0.28f));
        g.drawEllipse(eye.expanded(0.4f), 0.6f);
        g.setColour(role == macroYang ? palette.ink.withAlpha(0.35f) : palette.porcelain.withAlpha(0.25f));
        g.fillEllipse(eye);
    }

    // Forged iron rod anchored at the exact knob centre under a central rivet cap.
    {
        const auto ptrOuter = capRadius * 0.92f;
        const auto rodWidth = isSmall ? juce::jmax(3.2f, capRadius * 0.20f)
                                      : juce::jmax(5.2f, capRadius * 0.13f);
        const auto rRoot = rodWidth * 0.56f;
        const auto rTip  = rodWidth * 0.40f;
        const auto rivetRadius = juce::jmax(rRoot * 1.55f,
                                            isSmall ? juce::jmax(2.9f, capRadius * 0.22f)
                                                    : juce::jmax(5.0f, capRadius * 0.145f));
        juce::Path shadowPath;
        shadowPath.setUsingNonZeroWinding(true);
        shadowPath.startNewSubPath(-rRoot, 0.0f);
        shadowPath.lineTo(-rTip, -ptrOuter + rTip);
        shadowPath.quadraticTo(0.0f, -ptrOuter - rTip * 0.25f, rTip, -ptrOuter + rTip);
        shadowPath.lineTo(rRoot, 0.0f);
        shadowPath.closeSubPath();
        shadowPath.addEllipse(-rivetRadius, -rivetRadius, rivetRadius * 2.0f, rivetRadius * 2.0f);
        shadowPath.applyTransform(juce::AffineTransform::rotation(angle).translated(centre));
        juce::DropShadow(palette.ink.withAlpha(role == macroYang ? 0.48f : 0.78f),
                         juce::jmax(2, juce::roundToInt(rodWidth * 0.65f)),
                         { juce::roundToInt(rodWidth * 0.32f), juce::roundToInt(rodWidth * 0.52f) })
            .drawForPath(g, shadowPath);

        const auto rodLen = ptrOuter * scale;
        const auto rodRRoot = rRoot * scale;
        const auto rodRTip = rTip * scale;
        const auto rodRivet = rivetRadius * scale;
        const auto onDarkCap = role != macroYang;
        RodMaterial* matchedRod = nullptr;
        RodMaterial* sliderSlot = nullptr;
        for (auto& entry : rodMaterials) {
            if (entry.slider == &slider) {
                sliderSlot = &entry;
                if (entry.image.isValid() && entry.skin == skin && entry.onDarkCap == onDarkCap
                    && std::abs(entry.angle - angle) <= 1.0e-5f
                    && std::abs(entry.rodLen - rodLen) <= 1.0e-4f
                    && std::abs(entry.rRoot - rodRRoot) <= 1.0e-4f
                    && std::abs(entry.rTip - rodRTip) <= 1.0e-4f
                    && std::abs(entry.rivetR - rodRivet) <= 1.0e-4f) {
                    matchedRod = &entry;
                }
                break;
            }
        }
        if (matchedRod == nullptr) {
            auto& slot = sliderSlot != nullptr
                ? *sliderSlot
                : rodMaterials[(nextRodSlot++) % rodMaterials.size()];
            slot = { &slider, renderIronRod(rodLen, rodRRoot, rodRTip, rodRivet, angle, onDarkCap, palette),
                     rodLen, rodRRoot, rodRTip, rodRivet, angle, onDarkCap, skin };
            matchedRod = &slot;
        }
        const auto& rod = matchedRod->image;
        const auto pivotX = static_cast<float>(rod.getWidth()) * 0.5f;
        const auto pivotY = static_cast<float>(rod.getHeight() - rod.getWidth() / 2);
        g.setOpacity(1.0f);
        g.drawImageTransformed(rod, juce::AffineTransform::scale(1.0f / scale)
                                        .translated(-pivotX / scale, -pivotY / scale)
                                        .rotated(angle)
                                        .translated(centre));
    }

    if (slider.hasKeyboardFocus(false)) {
        g.setColour(tint.withAlpha(0.55f));
        g.drawEllipse(dial.reduced(1.0f), 1.4f);
    }

    if (dimmed)
        g.endTransparencyLayer();
}

juce::Rectangle<float> YinYengLookAndFeel::toggleTextArea(const juce::ToggleButton& button) {
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    return bounds.withTrimmedLeft(bounds.getHeight() * 0.92f).reduced(4.0f, 0.0f);
}

void YinYengLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool /*down*/) {
    const auto& palette = this->palette;
    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const auto on = button.getToggleState();
    const auto& id = button.getComponentID();
    const auto accent = id == yinyeng::params::kPunish
        ? palette.vermilion
        : (id == yinyeng::params::kBypass ? palette.yangTint : palette.yinTint);

    g.setColour(on ? accent.withAlpha(0.18f) : palette.slate.darker(0.12f));
    g.fillRoundedRectangle(bounds, bounds.getHeight() * 0.5f);
    g.setColour(on ? accent.withAlpha(0.85f) : (highlighted ? palette.muted.withAlpha(0.65f) : palette.hairline));
    g.drawRoundedRectangle(bounds, bounds.getHeight() * 0.5f, on ? 1.4f : 1.0f);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.porcelain);
        g.drawRoundedRectangle(bounds, bounds.getHeight() * 0.5f, focusOutline);
    }

    const auto lampSize = bounds.getHeight() * 0.42f;
    const auto lamp = juce::Rectangle<float>(lampSize, lampSize)
                          .withCentre({ bounds.getX() + bounds.getHeight() * 0.5f, bounds.getCentreY() });
    if (on) {
        g.setColour(accent);
        g.fillEllipse(lamp);
        g.setColour(accent.withAlpha(0.28f));
        g.fillEllipse(lamp.expanded(lampSize * 0.45f));
        g.setColour(palette.ink);
        g.fillEllipse(lamp.reduced(lampSize * 0.30f));
    } else {
        g.setColour(palette.muted);
        g.drawEllipse(lamp.reduced(0.7f), 1.4f);
    }

    const auto textArea = toggleTextArea(button);
    g.setColour(on ? palette.porcelain : palette.muted.brighter(highlighted ? 0.4f : 0.0f));
    // At the body size AUTO GAIN would be squeezed inside the 820 px pill.
    g.setFont(captionFont(textCaption, true));
    if (textArea.getWidth() >= 24.0f) // a lamp-only pill has no room for a caption
        g.drawFittedText(button.getButtonText(), textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void YinYengLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box) {
    const auto& palette = this->palette;
    const auto bounds = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(1.0f);
    g.setColour(palette.slate.darker(0.12f));
    g.fillRoundedRectangle(bounds, radiusMedium);
    g.setColour(box.isMouseOver(true) ? palette.muted.withAlpha(0.65f) : palette.hairline);
    g.drawRoundedRectangle(bounds, radiusMedium, 1.0f);
    if (box.hasKeyboardFocus(false)) {
        g.setColour(palette.porcelain);
        g.drawRoundedRectangle(bounds, radiusMedium, focusOutline);
    }

    juce::Path arrow;
    const auto cx = bounds.getRight() - 15.0f;
    const auto cy = bounds.getCentreY();
    arrow.startNewSubPath(cx - 4.5f, cy - 2.2f);
    arrow.lineTo(cx, cy + 2.8f);
    arrow.lineTo(cx + 4.5f, cy - 2.2f);
    g.setColour(palette.muted);
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
}

void YinYengLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(10, 0, box.getWidth() - 30, box.getHeight());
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
    const auto& palette = this->palette;
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    // Borderless, flush value readout: the white outline of the default text box
    // fights with the engraved dial styling.
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineWhenEditingColourId, roleTint(roleOf(slider), palette).withAlpha(0.7f));
    label->setColour(juce::Label::backgroundWhenEditingColourId, palette.slate);
    label->setColour(juce::Label::textWhenEditingColourId, palette.porcelain);
    label->setJustificationType(juce::Justification::centred);
    const auto role = roleOf(slider);
    label->setFont(captionFont(role == macroNone ? textBody : textValue, role != macroNone));
    if (role != macroNone) {
        label->setColour(juce::Label::textColourId, roleTint(role, palette));
        label->setAlpha(0.0f);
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

void YinYengLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                                              bool highlighted, bool down) {
    juce::LookAndFeel_V4::drawButtonBackground(g, button, colour, highlighted, down);
    if (button.hasKeyboardFocus(false)) {
        g.setColour(palette.porcelain);
        g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(1.0f), 6.0f, focusOutline); // JUCE's own button corner
    }
}

juce::Font YinYengLookAndFeel::getTextButtonFont(juce::TextButton&, int) {
    return captionFont(textBody, true);
}

juce::Font YinYengLookAndFeel::getPopupMenuFont() {
    return captionFont(textBody);
}

void YinYengLookAndFeel::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                                    const juce::String& sectionName) {
    // JUCE's version calls boldened(), which drops a bundled typeface for a system one; the layout is its own.
    g.setFont(captionFont(textBody, true));
    g.setColour(findColour(juce::PopupMenu::headerTextColourId));
    g.drawFittedText(sectionName, area.getX() + 12, area.getY(), area.getWidth() - 16,
                     static_cast<int>(static_cast<float>(area.getHeight()) * 0.8f), juce::Justification::bottomLeft, 1);
}

juce::Font YinYengLookAndFeel::captionFont(float size, bool bold) const {
    // Mincho hairlines vanish at caption sizes, so small text takes the heavier face either way.
    return houseFont(bold || size < textBody ? semiBoldFace : regularFace, juce::jmax(textCaption, size))
        .withExtraKerningFactor(0.05f);
}

juce::Font YinYengLookAndFeel::titleFont(float size, bool bold) const {
    return houseFont(bold ? semiBoldFace : regularFace, size);
}
