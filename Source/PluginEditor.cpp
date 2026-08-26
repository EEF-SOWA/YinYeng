#include "PluginEditor.h"

namespace {
const auto black = juce::Colour(0xff0a0a0a);
const auto white = juce::Colour(0xfff7f7f5);

bool isYinControl(std::size_t index) {
    return index == 0 || index == 1 || index == 2 || index == 5 || index == 7;
}

void drawYinYang(juce::Graphics& g, juce::Rectangle<float> bounds) {
    const auto center = bounds.getCentre();
    const auto radius = bounds.getWidth() * 0.5f;

    juce::Path outerInk;
    outerInk.startNewSubPath(center.x - radius * 0.98f, center.y + radius * 0.02f);
    outerInk.cubicTo(center.x - radius * 0.96f, center.y - radius * 0.57f,
                     center.x - radius * 0.47f, center.y - radius * 1.04f,
                     center.x + radius * 0.02f, center.y - radius * 0.98f);
    outerInk.cubicTo(center.x + radius * 0.56f, center.y - radius * 0.96f,
                     center.x + radius * 1.02f, center.y - radius * 0.48f,
                     center.x + radius * 0.97f, center.y + radius * 0.03f);
    outerInk.cubicTo(center.x + radius * 0.94f, center.y + radius * 0.59f,
                     center.x + radius * 0.48f, center.y + radius * 1.02f,
                     center.x - radius * 0.02f, center.y + radius * 0.99f);
    outerInk.cubicTo(center.x - radius * 0.57f, center.y + radius * 0.96f,
                     center.x - radius * 1.02f, center.y + radius * 0.50f,
                     center.x - radius * 0.98f, center.y + radius * 0.02f);
    outerInk.closeSubPath();

    juce::Path lowerWash;
    lowerWash.startNewSubPath(center.x - radius * 0.98f, center.y + radius * 0.02f);
    lowerWash.cubicTo(center.x - radius * 0.95f, center.y + radius * 0.55f,
                      center.x - radius * 0.48f, center.y + radius * 1.01f,
                      center.x - radius * 0.02f, center.y + radius * 0.99f);
    lowerWash.cubicTo(center.x + radius * 0.48f, center.y + radius * 1.01f,
                      center.x + radius * 0.94f, center.y + radius * 0.56f,
                      center.x + radius * 0.97f, center.y + radius * 0.03f);
    lowerWash.cubicTo(center.x + radius * 0.55f, center.y + radius * 0.02f,
                      center.x + radius * 0.28f, center.y - radius * 0.01f,
                      center.x, center.y + radius * 0.01f);
    lowerWash.cubicTo(center.x - radius * 0.28f, center.y + radius * 0.03f,
                      center.x - radius * 0.58f, center.y - radius * 0.01f,
                      center.x - radius * 0.98f, center.y + radius * 0.02f);
    lowerWash.closeSubPath();

    const auto makeLobe = [&center, radius](float vertical) {
        juce::Path lobe;
        lobe.startNewSubPath(center.x - radius * 0.48f, center.y + radius * (vertical - 0.02f));
        lobe.cubicTo(center.x - radius * 0.40f, center.y + radius * (vertical - 0.45f),
                     center.x + radius * 0.32f, center.y + radius * (vertical - 0.49f),
                     center.x + radius * 0.48f, center.y + radius * (vertical - 0.03f));
        lobe.cubicTo(center.x + radius * 0.53f, center.y + radius * (vertical + 0.39f),
                     center.x + radius * 0.28f, center.y + radius * (vertical + 0.53f),
                     center.x, center.y + radius * (vertical + 0.49f));
        lobe.cubicTo(center.x - radius * 0.31f, center.y + radius * (vertical + 0.53f),
                     center.x - radius * 0.54f, center.y + radius * (vertical + 0.37f),
                     center.x - radius * 0.48f, center.y + radius * (vertical - 0.02f));
        lobe.closeSubPath();
        return lobe;
    };

    g.setColour(black);
    g.fillPath(outerInk);
    g.setColour(white);
    g.fillPath(lowerWash);
    g.fillPath(makeLobe(-0.47f));
    g.setColour(black);
    g.fillPath(makeLobe(0.46f));

    g.setColour(black);
    g.fillEllipse({ center.x - radius * 0.12f, center.y - radius * 0.63f,
                    radius * 0.26f, radius * 0.23f });
    g.setColour(white);
    g.fillEllipse({ center.x - radius * 0.13f, center.y + radius * 0.38f,
                    radius * 0.25f, radius * 0.23f });

    g.setColour(black.withAlpha(0.24f));
    g.strokePath(outerInk, juce::PathStrokeType(6.0f));
    g.setColour(black);
    g.strokePath(outerInk, juce::PathStrokeType(2.0f));
}
}

YinYengAudioProcessorEditor::YinYengAudioProcessorEditor(YinYengAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p) {
    title.setText("YIN & YENG", juce::dontSendNotification);
    title.setJustificationType(juce::Justification::centred);
    title.setFont(juce::Font(juce::FontOptions("YuMincho", "Medium", 30.0f)
                                  .withKerningFactor(0.08f)));
    title.setColour(juce::Label::textColourId, black);
    addAndMakeVisible(title);

    constexpr std::array<const char*, 10> ids {
        "inputTrim", "yinEffect", "yinCurve", "yangDrive", "yangMix",
        "tapeDrive", "tapeBias", "tapeMix", "dryWet", "outputTrim"
    };
    constexpr std::array<const char*, 10> names {
        "Input", "Odd Drive", "Odd Shape", "Even Drive", "Even Mix",
        "Tape Body", "Asymmetry", "Tape Mix", "Dry/Wet", "Output"
    };
    constexpr std::array<std::array<double, 3>, 10> ranges {{
        {{ -24.0, 24.0, 0.01 }}, {{ 0.0, 1.0, 0.001 }}, {{ -1.0, 1.0, 0.001 }},
        {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }},
        {{ -1.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }}, {{ 0.0, 1.0, 0.001 }},
        {{ -24.0, 24.0, 0.01 }}
    }};
    for (std::size_t i = 0; i < sliders.size(); ++i) {
        const auto yinControl = isYinControl(i);
        const auto foreground = yinControl ? white : black;
        const auto background = yinControl ? black : white;
        sliders[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sliders[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 62, 18);
        sliders[i].setRange(ranges[i][0], ranges[i][1], ranges[i][2]);
        sliders[i].setColour(juce::Slider::rotarySliderFillColourId, foreground);
        sliders[i].setColour(juce::Slider::rotarySliderOutlineColourId, foreground.withAlpha(0.35f));
        sliders[i].setColour(juce::Slider::thumbColourId, foreground);
        sliders[i].setColour(juce::Slider::textBoxTextColourId, foreground);
        sliders[i].setColour(juce::Slider::textBoxBackgroundColourId, background);
        sliders[i].setColour(juce::Slider::textBoxOutlineColourId, foreground.withAlpha(0.55f));
        if (i == 0 || i == sliders.size() - 1)
            sliders[i].setTextValueSuffix(" dB");
        addAndMakeVisible(sliders[i]);
        labels[i].setText(names[i], juce::dontSendNotification);
        labels[i].setJustificationType(juce::Justification::centred);
        labels[i].setColour(juce::Label::textColourId, foreground);
        addAndMakeVisible(labels[i]);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.parameters, ids[i], sliders[i]);
    }
    yinAlgorithmLabel.setText("Yin Algorithm", juce::dontSendNotification);
    algorithmLabel.setText("Yang Algorithm", juce::dontSendNotification);
    oversamplingLabel.setText("Oversampling", juce::dontSendNotification);
    for (auto* label : { &yinAlgorithmLabel, &algorithmLabel, &oversamplingLabel }) {
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, black);
        addAndMakeVisible(*label);
    }
    yinAlgorithm.addItemList({ "Soft Saturation", "Cubic", "Sine Shape" }, 1);
    algorithm.addItemList({ "Soft Clip", "Wave Fold", "Bit Crush", "Rectify" }, 1);
    oversampling.addItemList({ "2x", "4x" }, 1);
    for (auto* combo : { &yinAlgorithm, &algorithm, &oversampling }) {
        combo->setColour(juce::ComboBox::backgroundColourId, black);
        combo->setColour(juce::ComboBox::textColourId, white);
        combo->setColour(juce::ComboBox::outlineColourId, black);
        combo->setColour(juce::ComboBox::arrowColourId, white);
    }
    addAndMakeVisible(yinAlgorithm);
    addAndMakeVisible(algorithm);
    addAndMakeVisible(oversampling);
    yinAlgorithmAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "yinAlgorithm", yinAlgorithm);
    algorithmAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "yangAlgorithm", algorithm);
    oversamplingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, "oversampling", oversampling);
    multiband.setButtonText("Multiband");
    multiband.setColour(juce::ToggleButton::textColourId, black);
    multiband.setColour(juce::ToggleButton::tickColourId, black);
    addAndMakeVisible(multiband);
    multibandAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "multiband", multiband);
    setSize(760, 480);
}

void YinYengAudioProcessorEditor::paint(juce::Graphics& g) {
    juce::ColourGradient paper(white, 0.0f, 0.0f, white.darker(0.055f),
                               0.0f, static_cast<float>(getHeight()), false);
    g.setGradientFill(paper);
    g.fillAll();
    auto bounds = getLocalBounds().reduced(20);
    bounds.removeFromTop(54);
    auto stage = bounds.removeFromTop(280);
    auto yinPanel = stage.removeFromLeft(220);
    auto yangPanel = stage.removeFromRight(220);
    g.setColour(black.withAlpha(0.13f));
    g.fillRoundedRectangle(yinPanel.translated(0, 5).toFloat(), 12.0f);
    g.fillRoundedRectangle(yangPanel.translated(0, 5).toFloat(), 12.0f);

    juce::ColourGradient yinSurface(black.brighter(0.14f), yinPanel.getX(), yinPanel.getY(),
                                    black, yinPanel.getRight(), yinPanel.getBottom(), false);
    g.setGradientFill(yinSurface);
    g.fillRoundedRectangle(yinPanel.toFloat(), 12.0f);
    juce::ColourGradient yangSurface(white, yangPanel.getX(), yangPanel.getY(),
                                     white.darker(0.045f), yangPanel.getRight(), yangPanel.getBottom(), false);
    g.setGradientFill(yangSurface);
    g.fillRoundedRectangle(yangPanel.toFloat(), 12.0f);
    g.setColour(black);
    g.drawRoundedRectangle(yangPanel.toFloat(), 12.0f, 2.0f);
    g.setColour(white.withAlpha(0.16f));
    g.drawRoundedRectangle(yinPanel.reduced(1).toFloat(), 11.0f, 1.0f);
    g.setColour(white.withAlpha(0.75f));
    g.drawRoundedRectangle(yangPanel.reduced(2).toFloat(), 10.0f, 1.0f);

    g.setFont(juce::Font(juce::FontOptions("YuMincho", "Medium", 18.0f)));
    g.setColour(white);
    g.drawText("YIN", yinPanel.reduced(14).removeFromTop(22), juce::Justification::centredLeft);
    g.setFont(juce::Font(juce::FontOptions("YuMincho", "Medium", 10.0f)
                              .withKerningFactor(0.10f)));
    g.drawText("ODD HARMONICS", yinPanel.reduced(14).withTrimmedTop(20).removeFromTop(18),
               juce::Justification::centredLeft);
    g.setFont(juce::Font(juce::FontOptions("YuMincho", "Medium", 18.0f)));
    g.setColour(black);
    g.drawText("YANG", yangPanel.reduced(14).removeFromTop(22), juce::Justification::centredRight);
    g.setFont(juce::Font(juce::FontOptions("YuMincho", "Medium", 10.0f)
                              .withKerningFactor(0.10f)));
    g.drawText("EVEN HARMONICS", yangPanel.reduced(14).withTrimmedTop(20).removeFromTop(18),
               juce::Justification::centredRight);

    const auto size = static_cast<float>(std::min(stage.getWidth(), stage.getHeight()) - 34);
    const auto symbol = juce::Rectangle<float>(static_cast<float>(stage.getCentreX()) - size * 0.5f,
                                                static_cast<float>(stage.getCentreY()) - size * 0.5f,
                                                size, size);
    g.setColour(black.withAlpha(0.14f));
    g.fillEllipse(symbol.translated(4.0f, 6.0f));
    drawYinYang(g, symbol);
}

void YinYengAudioProcessorEditor::resized() {
    auto bounds = getLocalBounds().reduced(20);
    title.setBounds(bounds.removeFromTop(54));
    auto stage = bounds.removeFromTop(280);
    auto yinPanel = stage.removeFromLeft(220).reduced(14);
    auto yangPanel = stage.removeFromRight(220).reduced(14);
    const auto layoutColumn = [this](juce::Rectangle<int> panel, const std::array<std::size_t, 5>& order) {
        panel.removeFromTop(34);
        const auto rowHeight = panel.getHeight() / static_cast<int>(order.size());
        for (const auto index : order) {
            auto row = panel.removeFromTop(rowHeight);
            labels[index].setBounds(row.removeFromTop(15));
            sliders[index].setBounds(row.reduced(2));
        }
    };
    layoutColumn(yinPanel, { 0, 1, 2, 5, 7 });
    layoutColumn(yangPanel, { 3, 4, 6, 8, 9 });

    auto selectors = bounds.removeFromTop(46);
    auto yinAlgorithmArea = selectors.removeFromLeft(210);
    yinAlgorithmLabel.setBounds(yinAlgorithmArea.removeFromTop(18));
    yinAlgorithm.setBounds(yinAlgorithmArea.reduced(2));
    auto algorithmArea = selectors.removeFromRight(210);
    algorithmLabel.setBounds(algorithmArea.removeFromTop(18));
    algorithm.setBounds(algorithmArea.reduced(2));
    auto oversamplingArea = selectors.withSizeKeepingCentre(130, 46);
    oversamplingLabel.setBounds(oversamplingArea.removeFromTop(18));
    oversampling.setBounds(oversamplingArea.reduced(2));
    auto options = bounds.removeFromTop(42);
    const auto multibandArea = options.withSizeKeepingCentre(150, 24);
    multiband.setBounds(multibandArea);
}

juce::AudioProcessorEditor* YinYengAudioProcessor::createEditor() {
    return new YinYengAudioProcessorEditor(*this);
}
