#pragma once

#include <JuceHeader.h>

// Slim vertical level meter with a slow-falling peak marker.
class YinYengMeter final : public juce::Component,
                           public juce::SettableTooltipClient {
public:
    explicit YinYengMeter(bool isOutput);
    void setLevel(float linearPeak) noexcept;
    void clearPeakAndClip() noexcept;
    static float yForDb(float db, int height) noexcept;
    bool isClipping() const noexcept { return clipFrames > 0; }
    float getHold() const noexcept { return hold; }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    static constexpr int cells = 30;
    static constexpr float innerInset = 2.5f;

    float level = 0.0f;
    float hold = 0.0f;
    // About one second at the editor's 30 Hz refresh.
    static constexpr int clipHoldFrames = 30;
    int clipFrames = 0;
};
