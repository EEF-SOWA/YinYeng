#include "DSP/YangCompressor.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// RMS window: with the attack stage after it, a 100 Hz sine's 200 Hz
// detector ripple leaves well under 0.1 dB of gain ripple.
constexpr double kDetectorMs = 6.0;
// Opto-like attack: slower than the 1.3 ms sag and 1.5 ms grid charge so
// this stage shapes the body, not the edge.
constexpr double kAttackMs = 8.0;
// First release stage (LA-2A-like ~50% recovery in tens of ms).
constexpr double kFastReleaseMs = 90.0;
// The slow cell only charges when compression is held this long, which is
// what makes the release program dependent.
constexpr double kSlowChargeMs = 700.0;
constexpr double kSlowReleaseMs = 1600.0;
double onePoleCoefficient(double sampleRate, double timeMs) noexcept {
    return std::exp(-1.0 / (sampleRate * timeMs * 0.001));
}
}

void YangCompressor::prepare(double sampleRate) noexcept {
    const auto rate = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 48000.0;
    detectorCoefficient = onePoleCoefficient(rate, kDetectorMs);
    attackCoefficient = onePoleCoefficient(rate, kAttackMs);
    fastReleaseCoefficient = onePoleCoefficient(rate, kFastReleaseMs);
    slowChargeCoefficient = onePoleCoefficient(rate, kSlowChargeMs);
    slowReleaseCoefficient = onePoleCoefficient(rate, kSlowReleaseMs);
    reset();
}

void YangCompressor::reset() noexcept {
    meanSquare = 0.0;
    fastReduction = 0.0;
    slowReduction = 0.0;
}

float YangCompressor::nextGain(float detectorInput) noexcept {
    return nextGainInline(detectorInput);
}

float YangCompressor::staticGain(float sinePeak) noexcept {
    const auto peak = static_cast<double>(sinePeak);
    if (!std::isfinite(peak))
        return std::isnan(peak) ? 1.0f : static_cast<float>(1.0 - kDepth);
    const auto meanSquare = 0.5 * peak * peak;
    // Mean square of a -6 dBFS-peak sine gets half the 4 dB depth.
    return static_cast<float>(1.0 - kDepth * meanSquare / (meanSquare + kThresholdMeanSquare));
}

} // namespace yinyeng
