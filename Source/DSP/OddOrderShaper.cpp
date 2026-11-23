#include "DSP/OddOrderShaper.h"

#include <cmath>

namespace yinyeng {

namespace {
// pi/2 gives the rest curve tanh's unit slope and unit ceiling, so it drops in for the drive tanh.
constexpr double kRestCurvature = 1.5707963267948966;
// Hot program doubles the curvature: the ceiling falls to 0.5 and H5..H9 arrive sooner.
constexpr double kDensityDepth = 1.0;
// Envelope (input units) at which half the depth is in; squared, so the law ignores sign.
constexpr double kDensityKnee = 1.0;
// Below this step the divided difference loses precision; the midpoint is exact to O(step^2).
constexpr double kAdaaMinStep = 1.0e-6;
// Inaudible inputs are zeroed so the history never holds denormals; symmetric, so oddness holds.
constexpr double kFlushFloor = 1.0e-30;

double curvature(double envelope) noexcept {
    const auto e2 = envelope * envelope;
    return kRestCurvature * (1.0 + kDensityDepth * e2 / (e2 + kDensityKnee * kDensityKnee));
}

double shape(double x, double g) noexcept {
    return std::atan(g * x) / g;
}

// d/dx = atan(g x) / g; even in x, so the divided difference stays exactly odd.
double antiderivative(double x, double g) noexcept {
    const auto gx = g * x;
    return (x * std::atan(gx) - std::log1p(gx * gx) / (2.0 * g)) / g;
}
} // namespace

void OddOrderShaper::prepare(double) noexcept {
    reset();
}

void OddOrderShaper::reset() noexcept {
    lastInput = 0.0;
}

float OddOrderShaper::process(float input, float envelope, bool antialias) noexcept {
    auto x = static_cast<double>(input);
    if (std::abs(x) < kFlushFloor)
        x = 0.0;
    const auto g = curvature(static_cast<double>(envelope));
    const auto x0 = lastInput;
    lastInput = x;
    if (!antialias)
        return static_cast<float>(shape(x, g));
    const auto step = x - x0;
    if (std::abs(step) < kAdaaMinStep)
        return static_cast<float>(shape(0.5 * (x + x0), g));
    return static_cast<float>((antiderivative(x, g) - antiderivative(x0, g)) / step);
}

void OddOrderShaper::processBlock(const float* input, const float* envelope, float* output,
                                  int numSamples) noexcept {
    for (int i = 0; i < numSamples; ++i)
        output[i] = process(input[i], envelope[i]);
}

} // namespace yinyeng
