#pragma once

#include <array>

namespace yinyeng {

// Push-pull 12AX7 stage for the YIN branch: the odd projection
// r(x) = 1/2 [g(x+b) - g(b-x)] of a normalised Koren plate curve g, so the
// residual is odd in x for any bias b. First-order ADAA runs through a
// tabulated antiderivative; the caller owns the grid-bias follower.
class KorenPushPull {
public:
    // Builds the curve tables (the only place exp/log/pow and the load-line
    // solve run) and resets the history. The stage is rate independent: its
    // only state is the one-sample ADAA history.
    void prepare() noexcept;
    void reset() noexcept { lastInput = 0.0f; }
    void copyStateFrom(const KorenPushPull& other) noexcept { lastInput = other.lastInput; }

    // ADAA-1 residual: the mean of r over [x[n-1], x[n]] at the current bias,
    // half a sample late. Bias is in input units; positive moves toward
    // cutoff. Small-signal gain is 1.2 at bias 0, matching the tanh stage.
    float process(float x, float bias) noexcept;
    // Unantialiased r(x). Still advances the history, so switching ADAA back
    // on never divides across the skipped span.
    float direct(float x, float bias) noexcept;

    // The exact normalised curve g(u) the tables are built from. Slow: tests
    // and offline analysis only.
    static double exactCurve(double u) noexcept;

private:
    static constexpr int kCells = 1024;
    // Quintic Hermite segment of the antiderivative G per cell, in the local
    // coordinate t in [0, 1]: G, g and g' all match at the nodes.
    // shortcut: 48 KB table per instance, identical in all; share one static table if channels x quality paths grow.
    std::array<std::array<double, 6>, kCells> segments {};
    float lastInput = 0.0f;

    double integralAt(double u) const noexcept;
    double curveAt(double u) const noexcept;
};

} // namespace yinyeng
