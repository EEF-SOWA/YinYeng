#include "PluginEditor.h"

#include <cstdint>
#include <initializer_list>

namespace {
const auto ink = juce::Colour(0xff0a0a0a);
const auto paper = juce::Colour(0xfff6f3eb);
const auto porcelain = juce::Colour(0xfffbfaf6);

juce::String unicodeText(std::initializer_list<juce::juce_wchar> codepoints) {
    juce::String result;
    for (const auto codepoint : codepoints)
        result += juce::String::charToString(codepoint);
    return result;
}

juce::String separatedText(const juce::String& left, const juce::String& right) {
    return left + " " + unicodeText({ 0x00b7 }) + " " + right;
}

bool isYinControl(std::size_t index) {
    return index == 1 || index == 2 || index == 5 || index == 7;
}

struct EditorLayout {
    juce::Rectangle<int> header;
    juce::Rectangle<int> yin;
    juce::Rectangle<int> centre;
    juce::Rectangle<int> yang;
};

EditorLayout makeLayout(juce::Rectangle<int> bounds) {
    auto content = bounds.reduced(20);
    auto header = content.removeFromTop(62);
    auto stage = content;
    constexpr int gap = 14;
    const auto sideWidth = std::min(294, std::max(240, (stage.getWidth() - 240 - gap * 2) / 2));
    auto yin = stage.removeFromLeft(sideWidth);
    stage.removeFromLeft(gap);
    auto yang = stage.removeFromRight(sideWidth);
    stage.removeFromRight(gap);
    return { header, yin, stage, yang };
}

juce::Rectangle<int> getSymbolArea(juce::Rectangle<int> centre) {
    centre = centre.reduced(6);
    centre.removeFromTop(68);
    centre.removeFromBottom(34);
    centre.removeFromBottom(118);
    return centre;
}

class InkLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    InkLookAndFeel() {
        setColour(juce::PopupMenu::backgroundColourId, porcelain);
        setColour(juce::PopupMenu::textColourId, ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, ink);
        setColour(juce::PopupMenu::highlightedTextColourId, porcelain);
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override {
        return juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 12.5f));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float position, float startAngle, float endAngle,
                          juce::Slider& slider) override {
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const auto isDarkDial = accent.getPerceivedBrightness() > 0.58f;
        const auto diameter = static_cast<float>(std::min(width, height)) - 8.0f;
        auto dial = juce::Rectangle<float>(diameter, diameter)
                        .withCentre({ static_cast<float>(x) + width * 0.5f,
                                      static_cast<float>(y) + height * 0.5f - 1.0f });
        const auto angle = startAngle + position * (endAngle - startAngle);
        const auto surface = isDarkDial ? juce::Colour(0xff171717) : juce::Colour(0xffeeeae0);
        const auto highlight = isDarkDial ? juce::Colour(0xff343434) : juce::Colour(0xffffffff);
        const auto lowlight = isDarkDial ? juce::Colour(0xff050505) : juce::Colour(0xffc9c3b7);

        g.setColour(ink.withAlpha(isDarkDial ? 0.34f : 0.16f));
        g.fillEllipse(dial.translated(1.5f, 2.5f));

        g.setColour(isDarkDial ? porcelain.withAlpha(0.14f) : ink.withAlpha(0.18f));
        g.fillEllipse(dial);
        dial = dial.reduced(2.0f);

        juce::ColourGradient body(highlight, dial.getTopLeft(), lowlight, dial.getBottomRight(), false);
        body.addColour(0.45, surface);
        g.setGradientFill(body);
        g.fillEllipse(dial);
        g.setColour(isDarkDial ? porcelain.withAlpha(0.18f) : ink.withAlpha(0.24f));
        g.drawEllipse(dial, 1.0f);

        const auto radius = dial.getWidth() * 0.5f;
        const auto centre = dial.getCentre();
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, radius - 7.0f, radius - 7.0f,
                            0.0f, startAngle, endAngle, true);
        g.setColour(accent.withAlpha(0.18f));
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));

        juce::Path valueArc;
        valueArc.addCentredArc(centre.x, centre.y, radius - 7.0f, radius - 7.0f,
                               0.0f, startAngle, angle, true);
        g.setColour(accent.withAlpha(0.92f));
        g.strokePath(valueArc, juce::PathStrokeType(3.1f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));

        const auto pointerStart = centre.getPointOnCircumference(radius * 0.22f, angle);
        const auto pointerEnd = centre.getPointOnCircumference(radius * 0.66f, angle);
        g.setColour(accent);
        g.drawLine({ pointerStart, pointerEnd }, 2.2f);
        g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(centre));

        juce::String valueText;
        if (slider.getMaximum() > 2.0)
            valueText = juce::String(slider.getValue(), 1) + " dB";
        else if (slider.getMinimum() >= 0.0)
            valueText = juce::String(juce::roundToInt(slider.getValue() * 100.0)) + "%";
        else
            valueText = juce::String(slider.getValue(), 2);
        g.setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 10.5f)));
        g.setColour(accent.withAlpha(0.92f));
        g.drawText(valueText, dial.withSizeKeepingCentre(dial.getWidth() * 0.62f, 18.0f),
                   juce::Justification::centred, false);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool,
                      int, int, int, int, juce::ComboBox& box) override {
        auto bounds = juce::Rectangle<float>(0.5f, 0.5f,
                                              static_cast<float>(width) - 1.0f,
                                              static_cast<float>(height) - 1.0f);
        const auto background = box.findColour(juce::ComboBox::backgroundColourId);
        const auto outline = box.findColour(juce::ComboBox::outlineColourId);
        const auto arrow = box.findColour(juce::ComboBox::arrowColourId);
        g.setColour(background);
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(outline);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
        const auto cx = static_cast<float>(width - 17);
        const auto cy = static_cast<float>(height) * 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath(cx - 3.5f, cy - 1.5f);
        chevron.lineTo(cx, cy + 2.0f);
        chevron.lineTo(cx + 3.5f, cy - 1.5f);
        g.setColour(arrow);
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted, bool) override {
        auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
        const auto selected = button.getToggleState();
        const auto control = bounds.removeFromLeft(34.0f).reduced(4.0f, 5.0f);
        g.setColour(selected ? ink : paper);
        g.fillEllipse(control);
        g.setColour(ink.withAlpha(shouldDrawButtonAsHighlighted ? 0.95f : 0.72f));
        g.drawEllipse(control, 1.2f);
        if (selected) {
            g.setColour(porcelain);
            g.fillEllipse(control.reduced(7.0f));
        }
        g.setColour(button.findColour(juce::ToggleButton::textColourId));
        g.setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 12.0f)));
        g.drawText(button.getButtonText(), bounds.reduced(2, 0), juce::Justification::centredLeft);
    }
};

void drawPaperTexture(juce::Graphics& g, juce::Rectangle<int> bounds) {
    for (int y = bounds.getY() + 3; y < bounds.getBottom(); y += 6) {
        const auto seed = static_cast<std::uint32_t>(y * 2654435761u + 2246822519u);
        const auto x = bounds.getX() + static_cast<int>(seed % static_cast<std::uint32_t>(std::max(1, bounds.getWidth())));
        const auto length = 7.0f + static_cast<float>((seed >> 9u) % 24u);
        const auto alpha = 0.018f + static_cast<float>((seed >> 17u) % 7u) * 0.003f;
        g.setColour(ink.withAlpha(alpha));
        g.drawLine(static_cast<float>(x), static_cast<float>(y),
                   static_cast<float>(x) + length, static_cast<float>(y) + 0.35f, 0.55f);
    }
}

void drawTaijitu(juce::Graphics& g, juce::Rectangle<float> bounds) {
    bounds = bounds.reduced(3.0f);
    const auto diameter = std::min(bounds.getWidth(), bounds.getHeight());
    const auto circle = juce::Rectangle<float>(diameter, diameter).withCentre(bounds.getCentre());
    const auto radius = diameter * 0.5f;
    const auto centre = circle.getCentre();
    juce::Path clip;
    clip.addEllipse(circle);

    g.saveState();
    g.reduceClipRegion(clip);
    g.setColour(porcelain);
    g.fillEllipse(circle);
    g.setColour(ink);
    g.fillRect(juce::Rectangle<float>(circle.getX(), circle.getY(), radius, diameter));

    const auto lobe = radius;
    g.setColour(porcelain);
    g.fillEllipse({ centre.x - lobe * 0.5f, circle.getY(), lobe, lobe });
    g.setColour(ink);
    g.fillEllipse({ centre.x - lobe * 0.5f, centre.y, lobe, lobe });

    const auto dot = radius * 0.22f;
    g.setColour(ink);
    g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({ centre.x, centre.y - radius * 0.5f }));
    g.setColour(porcelain);
    g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({ centre.x, centre.y + radius * 0.5f }));

    g.setColour(porcelain.withAlpha(0.10f));
    for (int i = 0; i < 8; ++i) {
        const auto yy = circle.getY() + 11.0f + i * (diameter - 22.0f) / 8.0f;
        g.drawLine(circle.getX() + 7.0f, yy, circle.getRight() - 7.0f, yy + 0.7f, 0.55f);
    }
    g.restoreState();

    g.setColour(ink.withAlpha(0.16f));
    g.drawEllipse(circle.translated(0.7f, -0.35f), 2.6f);
    g.setColour(ink);
    g.drawEllipse(circle, 1.35f);
}
}

YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), lookAndFeel(std::make_unique<InkLookAndFeel>()) {
    setLookAndFeel(lookAndFeel.get());
    setOpaque(true);

    title.setText(unicodeText({ 0x9670, 0x967d }), juce::dontSendNotification);
    title.setJustificationType(juce::Justification::centred);
    title.setFont(juce::Font(juce::FontOptions("AppleMyungjo", "Regular", 31.0f)));
    title.setColour(juce::Label::textColourId, ink);
    addAndMakeVisible(title);

    constexpr std::array<const char*, 10> ids {
        "inputTrim", "yinEffect", "yinCurve", "yangDrive", "yangMix",
        "tapeDrive", "tapeBias", "tapeMix", "dryWet", "outputTrim"
    };
    constexpr std::array<const char*, 10> names {
        "Input", "Odd Drive", "Odd Shape", "Even Drive", "Even Mix",
        "Odd Body", "Asymmetry", "Body Mix", "Dry/Wet", "Output"
    };
    constexpr std::array<std::array<double, 3>, 10> ranges {{
        {{ -24.0, 24.0, 0.01 }}, {{ 0.0, 1.0, 0.001 }}, {{ -1.0, 1.0, 0.001 }},
        {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }},
        {{ -1.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }},
        {{ -24.0, 24.0, 0.01 }}
    }};
    for (std::size_t i = 0; i < sliders.size(); ++i) {
        const auto foreground = isYinControl(i) ? porcelain : ink;
        sliders[i].setName(names[i]);
        sliders[i].setTooltip(juce::String(names[i]) + " harmonic control");
        sliders[i].setWantsKeyboardFocus(true);
        sliders[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sliders[i].setRotaryParameters(juce::MathConstants<float>::pi * 7.0f / 6.0f,
                                       juce::MathConstants<float>::pi * 5.0f / 2.0f, true);
        sliders[i].setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        sliders[i].setMouseDragSensitivity(180);
        sliders[i].setRange(ranges[i][0], ranges[i][1], ranges[i][2]);
        sliders[i].setColour(juce::Slider::rotarySliderFillColourId, foreground);
        sliders[i].setColour(juce::Slider::rotarySliderOutlineColourId, foreground.withAlpha(0.28f));
        sliders[i].setColour(juce::Slider::thumbColourId, foreground);
        addAndMakeVisible(sliders[i]);

        labels[i].setText(names[i], juce::dontSendNotification);
        labels[i].setJustificationType(juce::Justification::centred);
        labels[i].setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 13.0f)));
        labels[i].setColour(juce::Label::textColourId, foreground);
        addAndMakeVisible(labels[i]);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.parameters, ids[i], sliders[i]);
    }

    yinAlgorithmLabel.setText("ODD ALGORITHM", juce::dontSendNotification);
    algorithmLabel.setText("EVEN ALGORITHM", juce::dontSendNotification);
    oversamplingLabel.setText("OVERSAMPLING", juce::dontSendNotification);
    for (auto* label : { &yinAlgorithmLabel, &algorithmLabel, &oversamplingLabel }) {
        label->setJustificationType(juce::Justification::centred);
        label->setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 11.0f)));
        addAndMakeVisible(*label);
    }
    yinAlgorithmLabel.setColour(juce::Label::textColourId, porcelain.withAlpha(0.84f));
    algorithmLabel.setColour(juce::Label::textColourId, ink.withAlpha(0.78f));
    oversamplingLabel.setColour(juce::Label::textColourId, ink.withAlpha(0.78f));

    yinAlgorithm.addItemList({ "Soft Saturation", "Cubic", "Sine Shape", "Chebyshev III" }, 1);
    algorithm.addItemList({ "Asymmetric Soft", "Even Fold", "Magnitude Crush", "Rectify" }, 1);
    oversampling.addItemList({ separatedText("2x", "High"), separatedText("4x", "Ultra") }, 1);

    yinAlgorithm.setColour(juce::ComboBox::backgroundColourId, porcelain.withAlpha(0.08f));
    yinAlgorithm.setColour(juce::ComboBox::textColourId, porcelain);
    yinAlgorithm.setColour(juce::ComboBox::outlineColourId, porcelain.withAlpha(0.42f));
    yinAlgorithm.setColour(juce::ComboBox::arrowColourId, porcelain);
    algorithm.setColour(juce::ComboBox::backgroundColourId, porcelain);
    algorithm.setColour(juce::ComboBox::textColourId, ink);
    algorithm.setColour(juce::ComboBox::outlineColourId, ink.withAlpha(0.45f));
    algorithm.setColour(juce::ComboBox::arrowColourId, ink);
    oversampling.setColour(juce::ComboBox::backgroundColourId, ink);
    oversampling.setColour(juce::ComboBox::textColourId, porcelain);
    oversampling.setColour(juce::ComboBox::outlineColourId, ink);
    oversampling.setColour(juce::ComboBox::arrowColourId, porcelain);

    for (auto* combo : { &yinAlgorithm, &algorithm, &oversampling }) {
        combo->setWantsKeyboardFocus(true);
        addAndMakeVisible(*combo);
    }
    yinAlgorithmAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "yinAlgorithm", yinAlgorithm);
    algorithmAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "yangAlgorithm", algorithm);
    oversamplingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "oversampling", oversampling);

    multiband.setButtonText("MULTIBAND");
    multiband.setColour(juce::ToggleButton::textColourId, ink);
    multiband.setColour(juce::ToggleButton::tickColourId, ink);
    multiband.setWantsKeyboardFocus(true);
    addAndMakeVisible(multiband);
    multibandAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "multiband", multiband);

    setResizable(true, true);
    setResizeLimits(820, 560, 1100, 760);
    setSize(920, 620);
}

YinYengAudioProcessorEditor::~YinYengAudioProcessorEditor() {
    setLookAndFeel(nullptr);
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    juce::ColourGradient background(porcelain, 0.0f, 0.0f, paper.darker(0.025f),
                                    0.0f, static_cast<float>(getHeight()), false);
    g.setGradientFill(background);
    g.fillAll();
    drawPaperTexture(g, getLocalBounds());

    const auto layout = makeLayout(getLocalBounds());
    auto headerRule = layout.header.withTrimmedTop(45).reduced(80, 0).toFloat();
    g.setColour(ink.withAlpha(0.22f));
    g.drawLine(headerRule.getX(), headerRule.getY(), headerRule.getCentreX() - 45.0f,
               headerRule.getY(), 0.8f);
    g.drawLine(headerRule.getCentreX() + 45.0f, headerRule.getY(), headerRule.getRight(),
               headerRule.getY(), 0.8f);
    g.setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 10.0f)
                             .withKerningFactor(0.12f)));
    g.setColour(ink.withAlpha(0.62f));
    g.drawText(separatedText("YIN & YENG", "HARMONIC SATURATOR"),
               layout.header.withTrimmedTop(38),
               juce::Justification::centredTop);

    g.setColour(ink.withAlpha(0.09f));
    g.fillRoundedRectangle(layout.yin.translated(1, 2).toFloat(), 6.0f);
    g.fillRoundedRectangle(layout.yang.translated(1, 2).toFloat(), 6.0f);

    juce::ColourGradient yinSurface(juce::Colour(0xff1b1b1b), layout.yin.getTopLeft().toFloat(),
                                    ink, layout.yin.getBottomRight().toFloat(), false);
    g.setGradientFill(yinSurface);
    g.fillRoundedRectangle(layout.yin.toFloat(), 6.0f);
    g.setColour(porcelain.withAlpha(0.16f));
    g.drawRoundedRectangle(layout.yin.reduced(1).toFloat(), 5.0f, 1.0f);

    g.setColour(porcelain.withAlpha(0.78f));
    g.fillRoundedRectangle(layout.yang.toFloat(), 6.0f);
    g.setColour(ink.withAlpha(0.78f));
    g.drawRoundedRectangle(layout.yang.toFloat(), 6.0f, 1.15f);

    g.setFont(juce::Font(juce::FontOptions("AppleMyungjo", "Regular", 26.0f)));
    g.setColour(porcelain);
    g.drawText(unicodeText({ 0x9670 }), layout.yin.reduced(16).removeFromTop(34),
               juce::Justification::centredLeft);
    g.setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 10.5f)
                             .withKerningFactor(0.08f)));
    g.setColour(porcelain.withAlpha(0.66f));
    g.drawText(separatedText("YIN", "ODD HARMONICS"),
               layout.yin.reduced(16).withTrimmedTop(31).removeFromTop(18),
               juce::Justification::centredLeft);

    g.setFont(juce::Font(juce::FontOptions("AppleMyungjo", "Regular", 26.0f)));
    g.setColour(ink);
    g.drawText(unicodeText({ 0x967d }), layout.yang.reduced(16).removeFromTop(34),
               juce::Justification::centredRight);
    g.setFont(juce::Font(juce::FontOptions("Apple SD Gothic Neo", "Medium", 10.5f)
                             .withKerningFactor(0.08f)));
    g.setColour(ink.withAlpha(0.64f));
    g.drawText(separatedText("YANG", "EVEN HARMONICS"),
               layout.yang.reduced(16).withTrimmedTop(31).removeFromTop(18),
               juce::Justification::centredRight);

    const auto symbolArea = getSymbolArea(layout.centre);
    const auto symbolSize = static_cast<float>(std::min({ 176, symbolArea.getWidth() - 8,
                                                          symbolArea.getHeight() - 8 }));
    const auto symbol = juce::Rectangle<float>(symbolSize, symbolSize)
                            .withCentre(symbolArea.getCentre().toFloat());
    g.setColour(ink.withAlpha(0.055f));
    g.fillEllipse(symbol.translated(1.5f, 2.0f));
    drawTaijitu(g, symbol);

    g.setColour(ink.withAlpha(0.14f));
    g.drawLine(static_cast<float>(layout.centre.getCentreX()),
               static_cast<float>(layout.centre.getY() + 62),
               static_cast<float>(layout.centre.getCentreX()),
               symbol.getY() - 7.0f, 0.7f);
    g.drawLine(static_cast<float>(layout.centre.getCentreX()), symbol.getBottom() + 7.0f,
               static_cast<float>(layout.centre.getCentreX()),
               static_cast<float>(symbolArea.getBottom()), 0.7f);
}

void YinYengAudioProcessorEditor::resized() {
    const auto layout = makeLayout(getLocalBounds());
    title.setBounds(layout.header.withHeight(37));

    const auto layoutPanel = [this](juce::Rectangle<int> panel,
                                    const std::vector<std::size_t>& order,
                                    juce::Label& selectorLabel,
                                    juce::ComboBox& selector) {
        panel = panel.reduced(14);
        panel.removeFromTop(58);
        auto selectorArea = panel.removeFromBottom(58);
        selectorLabel.setBounds(selectorArea.removeFromTop(18));
        selector.setBounds(selectorArea.reduced(4, 2));

        const auto rowHeight = panel.getHeight() / 2;
        const auto cellWidth = panel.getWidth() / 2;
        for (std::size_t position = 0; position < order.size(); ++position) {
            const auto index = order[position];
            const auto row = static_cast<int>(position / 2);
            const auto column = static_cast<int>(position % 2);
            auto cell = juce::Rectangle<int>(panel.getX() + column * cellWidth,
                                             panel.getY() + row * rowHeight,
                                             cellWidth, rowHeight);
            if (order.size() == 3 && position == 2)
                cell = cell.withX(panel.getCentreX() - cellWidth / 2);
            labels[index].setBounds(cell.removeFromTop(20).reduced(2, 0));
            sliders[index].setBounds(cell.reduced(4, 2));
        }
    };
    layoutPanel(layout.yin, { 1, 2, 5, 7 }, yinAlgorithmLabel, yinAlgorithm);
    layoutPanel(layout.yang, { 3, 4, 6 }, algorithmLabel, algorithm);

    auto centre = layout.centre.reduced(6);
    auto oversamplingArea = centre.removeFromTop(64).withSizeKeepingCentre(154, 58);
    oversamplingLabel.setBounds(oversamplingArea.removeFromTop(18));
    oversampling.setBounds(oversamplingArea.reduced(2));

    auto multibandArea = centre.removeFromBottom(34).withSizeKeepingCentre(132, 30);
    multiband.setBounds(multibandArea);
    auto globals = centre.removeFromBottom(118);
    constexpr std::array<std::size_t, 3> globalOrder { 0, 8, 9 };
    const auto globalWidth = globals.getWidth() / 3;
    for (std::size_t position = 0; position < globalOrder.size(); ++position) {
        const auto index = globalOrder[position];
        auto cell = juce::Rectangle<int>(globals.getX() + static_cast<int>(position) * globalWidth,
                                         globals.getY(), globalWidth, globals.getHeight());
        labels[index].setBounds(cell.removeFromTop(20).reduced(1, 0));
        sliders[index].setBounds(cell.reduced(1, 3));
    }
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
