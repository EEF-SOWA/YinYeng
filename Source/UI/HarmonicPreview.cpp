#include "HarmonicPreview.h"
#include "LookAndFeel.h"
#include "Tokens.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace yinyeng::ui::tokens;

constexpr int sampleCount = 64;
constexpr double pi = 3.14159265358979323846;

struct TrigTable {
    std::array<double, sampleCount> sinVal {};
    std::array<double, sampleCount> cosVal {};
    std::array<float, sampleCount> drySine {};

    TrigTable() noexcept {
        for (int k = 0; k < sampleCount; ++k) {
            const auto angle = 2.0 * pi * k / sampleCount;
            sinVal[static_cast<std::size_t>(k)] = std::sin(angle);
            cosVal[static_cast<std::size_t>(k)] = std::cos(angle);
            drySine[static_cast<std::size_t>(k)] = static_cast<float>(sinVal[static_cast<std::size_t>(k)]);
        }
    }
};

const TrigTable& trigTable() noexcept {
    static const TrigTable table;
    return table;
}

// A sine transform at harmonic n: odd n only sees odd functions, even n only even ones.
double harmonicMagnitude(const std::array<double, sampleCount>& samples, int n) noexcept {
    const auto& trig = trigTable();
    double re = 0.0, im = 0.0;
    for (int k = 0; k < sampleCount; ++k) {
        const auto idx = static_cast<std::size_t>((n * k) & (sampleCount - 1));
        const auto s = samples[static_cast<std::size_t>(k)];
        re += s * trig.cosVal[idx];
        im += s * trig.sinVal[idx];
    }
    return std::sqrt(re * re + im * im) / sampleCount;
}

// Snaps NaN/inf to the finite fallback before it reaches std::clamp.
double finiteOr(double value, double fallback) noexcept {
    return std::isfinite(value) ? value : fallback;
}

double softCeiling(double value) {
    constexpr double knee = 0.85;
    constexpr double ceiling = 1.25;
    const auto magnitude = std::abs(value);
    if (magnitude <= knee)
        return value;
    const auto span = ceiling - knee;
    return std::copysign(knee + span * std::tanh((magnitude - knee) / span), value);
}
} // namespace

HarmonicPreview::Snapshot HarmonicPreview::compute(const Params& p) noexcept {
    Snapshot snapshot;
    snapshot.dryWave = trigTable().drySine;
    if (p.bypassed) {
        snapshot.wetWave = snapshot.dryWave;
        return snapshot;
    }

    const auto punishGain = p.punish ? 1.85 : 1.0;
    const auto inputDb = finiteOr(p.inputDb, 0.0);
    const auto outputDb = finiteOr(p.outputDb, 0.0);
    const auto inDrive = std::clamp(std::pow(10.0, inputDb / 40.0), 0.35, 2.2) * punishGain;
    const auto residualTrim = p.punish ? 1.0 / 1.35 : 1.0;
    const auto yin = std::clamp(finiteOr(p.yin, 0.0), 0.0, 1.0);
    const auto yang = std::clamp(finiteOr(p.yang, 0.0), 0.0, 1.0);
    const auto mix = std::clamp(finiteOr(p.mix, 1.0), 0.0, 1.0);

    std::array<double, sampleCount> even;
    double mean = 0.0;
    for (int k = 0; k < sampleCount; ++k) {
        const auto s = static_cast<double>(snapshot.dryWave[static_cast<std::size_t>(k)]);
        const auto x = 0.65 * inDrive * s;
        const auto uEven = std::tanh(x * (1.0 + yang));
        const auto u2 = uEven * uEven;
        even[static_cast<std::size_t>(k)] = yang * (0.38 * u2 + 0.14 * u2 * u2);
        mean += even[static_cast<std::size_t>(k)];
    }
    mean /= sampleCount;

    // Above 0 dB the tape stage compresses the wet trace, so positive output still adds harmonics.
    const auto tapeActive = outputDb > 0.05;
    const auto tapeDrive = tapeActive ? std::pow(10.0, std::min(outputDb, 24.0) / 40.0) : 1.0;
    const auto tapeNorm = tapeActive ? std::tanh(tapeDrive / 0.85) : 1.0;
    // Odd and even parts are tracked separately so the spectrum keeps its parity:
    // the odd part (fundamental + YIN + tape) only feeds odd bins and the even part only even bins.
    std::array<double, sampleCount> wet;
    std::array<double, sampleCount> oddPart;
    std::array<double, sampleCount> evenPart;
    for (int k = 0; k < sampleCount; ++k) {
        const auto s = static_cast<double>(snapshot.dryWave[static_cast<std::size_t>(k)]);
        const auto x = 0.65 * inDrive * s;
        // Pure odd (x^3 + x^5) shape: no linear term, so the fundamental is never cancelled.
        const auto uOdd = std::tanh(x * (1.0 + 1.2 * yin));
        const auto u3 = uOdd * uOdd * uOdd;
        const auto oddResidual = yin * (-0.42 * u3 - 0.24 * u3 * uOdd * uOdd) * residualTrim;
        const auto evenResidual = (even[static_cast<std::size_t>(k)] - mean) * residualTrim;
        auto o = s + mix * oddResidual;
        auto e = mix * evenResidual;
        if (tapeActive) {
            o = 0.85 * std::tanh(o * tapeDrive / 0.85) / tapeNorm;
            e = 0.85 * std::tanh(e * tapeDrive / 0.85) / tapeNorm;
        }
        oddPart[static_cast<std::size_t>(k)] = o;
        evenPart[static_cast<std::size_t>(k)] = e;
        wet[static_cast<std::size_t>(k)] = o + e;
    }
    auto peak = 0.0;
    for (const auto& sample : wet)
        peak = std::max(peak, std::abs(sample));
    // Soft ceiling at 1.25 keeps the trace inside the plot well.
    for (int k = 0; k < sampleCount; ++k)
        snapshot.wetWave[static_cast<std::size_t>(k)] = static_cast<float>(softCeiling(wet[static_cast<std::size_t>(k)] / std::max(1.0, peak / 1.25)));

    // Fundamental from the odd part before the soft ceiling, so H2..H7 share its scaling at high drive.
    // The tape saturator only stretches the odd part's amplitude, so odd bins still divide by this.
    const auto fundamental = std::max(harmonicMagnitude(oddPart, 1), 1e-4);
    for (int h = 2; h <= 7; ++h) {
        auto magnitude = harmonicMagnitude(h % 2 == 1 ? oddPart : evenPart, h);
        if (p.analogFinish) {
            if (h == 6)
                magnitude *= 0.88;
            else if (h == 7)
                magnitude *= 0.80;
        }
        const auto db = 20.0 * std::log10(std::max(magnitude, 1.0e-12) / fundamental);
        snapshot.harmonics[static_cast<std::size_t>(h - 2)] = static_cast<float>(std::clamp((db + 48.0) / 38.0, 0.0, 1.0));
    }
    return snapshot;
}

void HarmonicPreview::paint(juce::Graphics& g, juce::Rectangle<int> bounds,
                            const YinYengLookAndFeel& lookAndFeel, const Snapshot& snapshot, const Params& p) {
    const auto& palette = lookAndFeel.getPalette();
    const auto area = bounds.toFloat();
    const auto dimmed = p.bypassed;

    // Recessed well, same 45-degree top-left shade as the meters.
    g.setColour(palette.surfaceWell);
    g.fillRoundedRectangle(area, radiusSmall);
    g.setColour(palette.hairline);
    g.drawRoundedRectangle(area.reduced(0.5f), radiusSmall, 1.0f);

    auto inner = bounds.reduced(space12, space8);
    if (inner.getHeight() < 64 || inner.getWidth() < 80)
        return;
    auto plot = inner.removeFromTop(inner.getHeight() * 58 / 100);
    inner.removeFromTop(space8);
    auto bars = inner;

    const auto plotArea = plot.toFloat().reduced(2.0f, 2.0f);
    const auto midY = plotArea.getCentreY();
    const auto amplitude = plotArea.getHeight() * 0.5f - 1.0f;

    // Engraved zero line and two faint reference hairlines.
    g.setColour(palette.hairline.withAlpha(0.7f));
    g.fillRect(plotArea.getX(), midY - 0.5f, plotArea.getWidth(), 1.0f);

    // One full cycle k = 0..sampleCount; the last point wraps to sample 0 so the trace closes at 2*pi (y = 0).
    // 1.155 peaks * 0.78 = 0.90 of the half-height, so the soft-ceilinged trace never clips flat in the plot.
    const auto pointFor = [&](const std::array<float, sampleCount>& wave, int k) {
        const auto t = static_cast<float>(k) / static_cast<float>(sampleCount);
        return juce::Point<float>(plotArea.getX() + plotArea.getWidth() * t,
                                  midY - amplitude * wave[static_cast<std::size_t>(k % sampleCount)] * 0.78f);
    };
    const auto buildPath = [&](const std::array<float, sampleCount>& wave) {
        juce::Path path;
        path.startNewSubPath(pointFor(wave, 0));
        for (int k = 1; k <= sampleCount; ++k)
            path.lineTo(pointFor(wave, k));
        return path;
    };
    {
        juce::Graphics::ScopedSaveState clipped(g);
        g.reduceClipRegion(plot);
        g.setColour(dimmed ? palette.textMuted.withAlpha(0.5f) : palette.textMuted.withAlpha(0.85f));
        g.fillPath(lookAndFeel.getCachedDryWavePath(plotArea, snapshot.dryWave));
        // Wet trace leans celadon when YIN dominates, gilt when YANG dominates, hanji when balanced.
        const auto yinLean = std::abs(p.yin);
        const auto yangLean = std::abs(p.yang);
        auto tint = palette.text;
        if (yinLean + yangLean > 1.0e-3) {
            const auto lean = (yangLean - yinLean) / (yinLean + yangLean);
            const auto tintAmount = std::min(1.0f, std::abs(static_cast<float>(lean)));
            tint = palette.text.interpolatedWith(lean > 0.0 ? palette.yang : palette.yin, tintAmount * 0.85f);
        }
        g.setColour(dimmed ? palette.textMuted.withAlpha(0.55f) : tint);
        g.strokePath(buildPath(snapshot.wetWave), juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Six harmonic bars H2..H7, odd harmonics celadon, even gilt.
    if (bars.getHeight() < 20)
        return;
    const auto barArea = bars.toFloat();
    const auto labelHeight = lookAndFeel.getMetrics().caption + 2.0f;
    const auto trackTop = barArea.getY() + 1.0f;
    const auto trackBottom = barArea.getBottom() - labelHeight - 2.0f;
    const auto barWidth = juce::jlimit(6.0f, 10.0f, barArea.getWidth() / 14.0f);
    const auto step = barArea.getWidth() / 6.0f;
    const auto font = lookAndFeel.captionFont(lookAndFeel.getMetrics().caption, true);
    for (int i = 0; i < 6; ++i) {
        const auto harmonic = i + 2;
        const auto odd = (harmonic % 2) == 1;
        const auto accent = odd ? palette.yin : palette.yang;
        const auto x = barArea.getX() + step * (static_cast<float>(i) + 0.5f);
        const auto track = juce::Rectangle<float>(x - barWidth * 0.5f, trackTop, barWidth, trackBottom - trackTop);
        g.setColour(palette.meterTrack.withAlpha(0.55f));
        g.fillRoundedRectangle(track, 1.0f);
        const auto value = std::clamp(snapshot.harmonics[static_cast<std::size_t>(i)], 0.0f, 1.0f);
        if (!dimmed && value > 0.001f) {
            const auto fillHeight = juce::jmax(1.0f, track.getHeight() * value);
            g.setColour(accent);
            g.fillRoundedRectangle(track.withTop(track.getBottom() - fillHeight), 1.0f);
        }
        g.setColour(dimmed ? palette.textMuted.withAlpha(0.6f) : palette.textMuted);
        g.setFont(font);
        g.drawText("H" + juce::String(harmonic),
                   juce::Rectangle<float>(x - step * 0.5f, barArea.getBottom() - labelHeight, step, labelHeight).toNearestInt(),
                   juce::Justification::centred, false);
    }
}
