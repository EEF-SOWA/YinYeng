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
// Mean square of a -6 dBFS-peak sine, which gets half the depth; the knee spans ~20 dB around it.
constexpr double kThresholdMeanSquare = 0.125;
// 1 - 10^(-4/20): bounded 4 dB depth; 8 dB undid the stereo density link and Eco alias ordering.
constexpr double kDepth = 0.36904265551980675;
// 30 dB above threshold the law is saturated; clamping there bounds the hold
// after a huge spike and keeps x^2 finite.
constexpr double kDetectorCeiling = 1000.0 * kThresholdMeanSquare;
// Below these the gain already rounds to exactly 1.0f; flushing keeps the
// decaying states out of the denormal range.
constexpr double kMeanSquareFloor = 1.0e-15;
constexpr double kReductionFloor = 1.0e-9;

double onePoleCoefficient(double sampleRate, double timeMs) noexcept {
    return std::exp(-1.0 / (sampleRate * timeMs * 0.001));
}

double targetReduction(double meanSquare) noexcept {
    return kDepth * meanSquare / (meanSquare + kThresholdMeanSquare);
}
}

void YangCompressor::prepare(double sampleRate) noexcept {
    const auto rate = sampleRate > 0.0 ? sampleRate : 48000.0;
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
    const auto x = static_cast<double>(detectorInput);
    // Written so a NaN square takes the ceiling instead of poisoning the state.
    const auto squared = x * x < kDetectorCeiling ? x * x : kDetectorCeiling;
    meanSquare = detectorCoefficient * meanSquare + (1.0 - detectorCoefficient) * squared;
    if (meanSquare < kMeanSquareFloor)
        meanSquare = 0.0;

    const auto target = targetReduction(meanSquare);
    const auto fastCoefficient = target > fastReduction ? attackCoefficient : fastReleaseCoefficient;
    fastReduction = target + fastCoefficient * (fastReduction - target);
    if (fastReduction < kReductionFloor)
        fastReduction = 0.0;

    const auto slowCoefficient = fastReduction > slowReduction ? slowChargeCoefficient
                                                               : slowReleaseCoefficient;
    slowReduction = fastReduction + slowCoefficient * (slowReduction - fastReduction);
    if (slowReduction < kReductionFloor)
        slowReduction = 0.0;

    return currentGain();
}

float YangCompressor::staticGain(float sinePeak) noexcept {
    const auto peak = static_cast<double>(sinePeak);
    return static_cast<float>(1.0 - targetReduction(0.5 * peak * peak));
}

} // namespace yinyeng
