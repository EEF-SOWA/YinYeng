#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace yinyeng {

// Jiles-Atherton hysteresis tape for ONE branch, reimplemented from Chowdhury,
// "Real-time physical modelling for analog tape machines" (DAFx-19):
// pre-emphasis -> record HF loss -> JA magnetisation (ADAA-1 on its reversible
// part) -> exact inverses -> head bump -> minimum-phase gap/spacing loss. The caller runs one instance per branch
// and channel at the internal (oversampled) rate. It is allocation-free with
// bounded per-sample work, so it is safe to call from an audio callback.
class JilesAthertonTape {
public:
    enum class Solver { rk2, rk4 };

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void setSolver(Solver newSolver) noexcept { solver = newSolver; }

    // amount (0..1) blends input -> taped. amount <= 0 returns input bit-exact
    // and drops the magnetic state, so an idle stage costs nothing.
    // Inline so the idle path costs the caller no out-of-line call per sample.
    float process(float input, float amount) noexcept {
        if (!(amount > 0.0f) || !std::isfinite(amount)) {
            if (!fresh)
                reset();
            return input;
        }
        return processTaped(input, std::min(amount, 1.0f));
    }
    void process(float* samples, std::size_t count, float amount) noexcept;
    static void processStereo(JilesAthertonTape& left, JilesAthertonTape& right,
                              float* leftSamples, float* rightSamples,
                              std::size_t count, float amount) noexcept;

    // Quality-path takeover. The magnetisation is rate-independent, so it is
    // carried over; the filters refill from the caller's primed block.
    void copyStateFrom(const JilesAthertonTape& other) noexcept;

    // The irreversible (remanent) part Mi of M = c L(H) + Mi: the only magnetic memory.
    double getIrreversibleMagnetisation() const noexcept { return irreversible; }

private:
    struct Biquad {
        double b0 = 1.0;
        double b1 = 0.0;
        double b2 = 0.0;
        double a1 = 0.0;
        double a2 = 0.0;
        double s1 = 0.0;
        double s2 = 0.0;

        double process(double input) noexcept;
        // For sections with b2 = a2 = 0, whose s2 stays zero.
        double processFirstOrder(double input) noexcept;
        void flush() noexcept;
        void clear() noexcept;
    };

    static Biquad firstOrderShelf(double zeroHz, double poleHz, double sampleRate) noexcept;
    static Biquad inverseOf(const Biquad& shelf) noexcept;
    float processTaped(float input, float amount) noexcept;

    Solver solver = Solver::rk2;
    Biquad preEmphasis;
    Biquad deEmphasis;
    Biquad recordLoss;
    Biquad recordInverse;
    Biquad headBump;
    Biquad gapLoss;
    Biquad droopCompensation;
    double irreversible = 0.0;
    double previousField = 0.0;
    // Langevin L and F at previousField, shared with the next sample's ADAA and first RK stage.
    double previousValue = 0.0;
    double previousAntiderivative = 0.0;
    double leakCoefficient = 1.0;
    double demagCoefficient = 1.0;
    std::size_t silenceHoldSamples = 0;
    std::size_t quietSamples = 0;
    bool fresh = true;
};

} // namespace yinyeng
