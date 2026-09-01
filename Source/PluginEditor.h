#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <array>
#include <memory>

class YinYengAudioProcessorEditor final : public juce::AudioProcessorEditor {
public:
    explicit YinYengAudioProcessorEditor(YinYengAudioProcessor&);
    ~YinYengAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    YinYengAudioProcessor& processor;
    std::unique_ptr<juce::LookAndFeel_V4> lookAndFeel;
    juce::Label title;
    std::array<juce::Slider, 10> sliders;
    std::array<juce::Label, 10> labels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> attachments;
    juce::ComboBox yinAlgorithm;
    juce::ComboBox algorithm;
    juce::ComboBox oversampling;
    juce::Label yinAlgorithmLabel;
    juce::Label algorithmLabel;
    juce::Label oversamplingLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> yinAlgorithmAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> algorithmAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> oversamplingAttachment;
    juce::ToggleButton multiband;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> multibandAttachment;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YinYengAudioProcessorEditor)
};
