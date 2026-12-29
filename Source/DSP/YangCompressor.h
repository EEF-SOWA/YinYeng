#pragma once

namespace yinyeng {

// Program-dependent gain for the YANG (even) residual. An even curve has no
// fundamental to compress, so YANG settles through a gain on its residual.
// The detector reads only x^2, so the gain sequence for -x equals that for x
// and the gained residual stays even. Feedforward RMS detector, rational
// opto-cell gain law (smooth knee, bounded depth) and a two-stage release:
// short peaks recover fast, sustained compression recovers slowly.
// Gain is unity below the knee and never above 1; makeup is the caller's.
class YangCompressor {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // Gain to multiply into the even residual this sample.
    float nextGain(float detectorInput) noexcept;
    // Inlined hot path preserving identical layout and bit-exact math for RustParityTests.
    inline float nextGainInline(float detectorInput) noexcept {
        const auto x = static_cast<double>(detectorInput);
        // Written so a NaN square takes the ceiling instead of poisoning the state.
        const auto squared = x * x < kDetectorCeiling ? x * x : kDetectorCeiling;
        meanSquare = detectorCoefficient * meanSquare + (1.0 - detectorCoefficient) * squared;
        if (meanSquare < kMeanSquareFloor)
            meanSquare = 0.0;

        const auto target = kDepth * meanSquare / (meanSquare + kThresholdMeanSquare);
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

    float currentGain() const noexcept {
        return static_cast<float>(1.0 - (fastReduction > slowReduction ? fastReduction : slowReduction));
    }
    void copyStateFrom(const YangCompressor& other) noexcept {
        meanSquare = other.meanSquare;
        fastReduction = other.fastReduction;
        slowReduction = other.slowReduction;
    }

    // Settled gain for a steady sine of this peak amplitude (the static curve).
    static float staticGain(float sinePeak) noexcept;

private:
    static constexpr double kThresholdMeanSquare = 0.125;
    static constexpr double kDepth = 0.36904265551980675;
    static constexpr double kDetectorCeiling = 1000.0 * kThresholdMeanSquare;
    static constexpr double kMeanSquareFloor = 1.0e-15;
    static constexpr double kReductionFloor = 1.0e-9;

    double detectorCoefficient = 0.0;
    double attackCoefficient = 0.0;
    double fastReleaseCoefficient = 0.0;
    double slowChargeCoefficient = 0.0;
    double slowReleaseCoefficient = 0.0;
    // Double: the slow stages step by ~1e-6 per sample at 384 kHz, which
    // float rounds away about 1% short of the target.
    double meanSquare = 0.0;
    // Reductions (1 - gain) so release decays toward exact zero instead of
    // creeping toward 1.0.
    double fastReduction = 0.0;
    double slowReduction = 0.0;
};

} // namespace yinyeng
