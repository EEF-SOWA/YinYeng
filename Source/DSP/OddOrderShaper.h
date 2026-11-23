#pragma once

namespace yinyeng {

// Odd-only harmonic generator for YIN: an arctan sigmoid S(x) = atan(g x) / g whose
// curvature g rises with a sign-blind program envelope. On a sine of amplitude a it
// carries exactly b_n = 2 rho^n / (n g), rho = (sqrt(1 + (g a)^2) - 1) / (g a), so at
// every level h3 > h5 > h7 > h9 with no nulls, and the order mix only grows with level.
// Unit small-signal slope, |output| <= 1 for any input. ADAA-1 evaluates the closed-form
// antiderivative with the current sample's curvature at both points, so nothing carries
// over between samples except the previous input.
class OddOrderShaper {
public:
    // The curve has no rate-dependent constant; prepare only resets.
    void prepare(double) noexcept;
    void reset() noexcept;
    void copyStateFrom(const OddOrderShaper& other) noexcept { lastInput = other.lastInput; }

    // input: the linear drive-domain signal (not a tanh output: a pre-clipped input
    // folds back into an H3 null). envelope: a sign-blind follower of that same signal
    // (|x| peak or RMS, same units). antialias false returns the direct curve and still
    // tracks the history so re-enabling never divides across a stale span.
    float process(float input, float envelope, bool antialias = true) noexcept;
    void processBlock(const float* input, const float* envelope, float* output,
                      int numSamples) noexcept;

private:
    double lastInput = 0.0;
};

} // namespace yinyeng
