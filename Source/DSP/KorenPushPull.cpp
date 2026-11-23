#include "DSP/KorenPushPull.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// 12AX7 constants of Koren's triode model (normankoren.com, Tubemodspice article 2).
constexpr double kMu = 100.0;
constexpr double kEx = 1.4;
constexpr double kKg1 = 1060.0;
constexpr double kKp = 600.0;
constexpr double kKvb = 300.0;
// The common 12AX7 voltage-amp load line: 250 V supply into a 100 k plate load.
constexpr double kSupplyVolts = 250.0;
constexpr double kPlateLoadOhms = 100.0e3;
// Grid rests at -1 V and one input unit is 1.5 V of grid, so |x| = 1 reaches
// both the cutoff knee (about -2.5 V on this load line) and grid conduction.
// Of the operating points scanned this one had the fewest H5/H7/H9 reversals.
constexpr double kGridRestVolts = -1.0;
constexpr double kGridVoltsPerUnit = 1.5;
// Grid-current knee: past about 0 V the grid conducts (Koren's 2 k plus diode)
// and an ~18 k source divides the swing to 10%. The 0.6 V width keeps the knee
// smooth enough that the odd orders stay close to monotonic.
constexpr double kGridKneeVolts = 0.6;
constexpr double kGridConductionRatio = 0.1;
// Small-signal gain of the tanh stage this replaces (kTriodeSatDrive) at b = 0.
constexpr double kSmallSignalGain = 1.2;
// x and b are limited so x + b never leaves the table: no extrapolation exists.
constexpr float kInputLimit = 5.0f;
constexpr float kBiasLimit = 1.0f;
constexpr double kSpan = 6.0;
// Below this step the divided difference loses digits to cancellation; the
// midpoint curve value is then within step^2 |g''| / 24 of the interval mean.
constexpr double kAdaaMinStep = 1.0e-5;

double softplus(double z) noexcept {
    return z > 0.0 ? z + std::log1p(std::exp(-z)) : std::log1p(std::exp(z));
}

struct PlateCurrent {
    double amps;
    double perPlateVolt;
    double perGridVolt;
};

// Koren plate current with its partial derivatives in plate and grid voltage.
PlateCurrent plateCurrent(double vg, double vp) noexcept {
    const auto s = std::sqrt(kKvb + vp * vp);
    const auto z = kKp * (1.0 / kMu + vg / s);
    const auto soft = softplus(z);
    const auto e1 = vp / kKp * soft;
    if (e1 <= 0.0)
        return { 0.0, 0.0, 0.0 };
    const auto sigmoid = 1.0 / (1.0 + std::exp(-z));
    const auto amps = std::pow(e1, kEx) / kKg1;
    const auto perE1 = kEx * amps / e1;
    return { amps,
             perE1 * (soft / kKp - vp * vp * vg * sigmoid / (s * s * s)),
             perE1 * vp * sigmoid / s };
}

struct PlatePoint {
    double volts;
    double perUnit;
};

// Plate voltage and its slope per input unit on the load line Vp = Vs - Ra Ip.
// The load-line residual is monotonic in Vp, so a bracketed Newton always lands.
PlatePoint platePoint(double u) noexcept {
    const auto drive = kGridRestVolts - kGridVoltsPerUnit * u;
    const auto knee = 1.0 - kGridConductionRatio;
    const auto vg = drive - knee * kGridKneeVolts * softplus(drive / kGridKneeVolts);
    auto lo = 0.0;
    auto hi = kSupplyVolts;
    auto vp = 0.5 * kSupplyVolts;
    for (int i = 0; i < 100; ++i) {
        const auto ip = plateCurrent(vg, vp);
        const auto residual = vp + kPlateLoadOhms * ip.amps - kSupplyVolts;
        (residual > 0.0 ? hi : lo) = vp;
        auto next = vp - residual / (1.0 + kPlateLoadOhms * ip.perPlateVolt);
        if (!(next > lo && next < hi))
            next = 0.5 * (lo + hi);
        const auto done = std::abs(next - vp) < 1.0e-12;
        vp = next;
        if (done)
            break;
    }
    const auto ip = plateCurrent(vg, vp);
    const auto perGridVolt = -kPlateLoadOhms * ip.perGridVolt / (1.0 + kPlateLoadOhms * ip.perPlateVolt);
    const auto gridPerDrive = 1.0 - knee / (1.0 + std::exp(-drive / kGridKneeVolts));
    return { vp, -kGridVoltsPerUnit * gridPerDrive * perGridVolt };
}

float limit(float value, float bound) noexcept {
    return std::isnan(value) ? 0.0f : std::clamp(value, -bound, bound);
}
} // namespace

double KorenPushPull::exactCurve(double u) noexcept {
    const auto rest = platePoint(0.0);
    return (platePoint(u).volts - rest.volts) * kSmallSignalGain / rest.perUnit;
}

void KorenPushPull::prepare() noexcept {
    const auto rest = platePoint(0.0);
    const auto scale = kSmallSignalGain / rest.perUnit;
    const auto width = 2.0 * kSpan / kCells;
    std::array<double, kCells + 1> value {};
    std::array<double, kCells + 1> slope {};
    std::array<double, kCells + 1> integral {};
    const auto node = [width](int i) { return -kSpan + width * i; };
    for (int i = 0; i <= kCells; ++i) {
        const auto p = platePoint(node(i));
        value[static_cast<std::size_t>(i)] = (p.volts - rest.volts) * scale;
        slope[static_cast<std::size_t>(i)] = p.perUnit * scale;
    }
    // Three-point Gauss-Legendre per cell is exact to degree 5, past the quintic segments.
    const auto cellIntegral = [&](int i) {
        constexpr double kOffset = 0.7745966692414834;
        const auto centre = node(i) + 0.5 * width;
        const auto half = 0.5 * width;
        const auto g = [&](double u) { return (platePoint(u).volts - rest.volts) * scale; };
        return half * (5.0 * g(centre - half * kOffset) + 8.0 * g(centre) + 5.0 * g(centre + half * kOffset)) / 9.0;
    };
    // G(0) = 0 at the centre node, integrated outward so rounding never crosses the operating point.
    constexpr int kCentre = kCells / 2;
    for (int i = kCentre + 1; i <= kCells; ++i)
        integral[static_cast<std::size_t>(i)] = integral[static_cast<std::size_t>(i - 1)] + cellIntegral(i - 1);
    for (int i = kCentre - 1; i >= 0; --i)
        integral[static_cast<std::size_t>(i)] = integral[static_cast<std::size_t>(i + 1)] - cellIntegral(i);
    for (std::size_t i = 0; i < segments.size(); ++i) {
        auto& c = segments[i];
        c[0] = integral[i];
        c[1] = width * value[i];
        c[2] = 0.5 * width * width * slope[i];
        const auto d0 = integral[i + 1] - (c[0] + c[1] + c[2]);
        const auto d1 = width * value[i + 1] - (c[1] + 2.0 * c[2]);
        const auto d2 = width * width * slope[i + 1] - 2.0 * c[2];
        c[3] = 10.0 * d0 - 4.0 * d1 + 0.5 * d2;
        c[4] = -15.0 * d0 + 7.0 * d1 - d2;
        c[5] = 6.0 * d0 - 3.0 * d1 + 0.5 * d2;
    }
    reset();
}

double KorenPushPull::integralAt(double u) const noexcept {
    const auto pos = (u + kSpan) * (kCells / (2.0 * kSpan));
    const auto cell = std::clamp(static_cast<int>(pos), 0, kCells - 1);
    const auto t = pos - cell;
    const auto& c = segments[static_cast<std::size_t>(cell)];
    return c[0] + t * (c[1] + t * (c[2] + t * (c[3] + t * (c[4] + t * c[5]))));
}

double KorenPushPull::curveAt(double u) const noexcept {
    const auto pos = (u + kSpan) * (kCells / (2.0 * kSpan));
    const auto cell = std::clamp(static_cast<int>(pos), 0, kCells - 1);
    const auto t = pos - cell;
    const auto& c = segments[static_cast<std::size_t>(cell)];
    return (c[1] + t * (2.0 * c[2] + t * (3.0 * c[3] + t * (4.0 * c[4] + t * 5.0 * c[5]))))
         * (kCells / (2.0 * kSpan));
}

float KorenPushPull::process(float x, float bias) noexcept {
    const auto x1 = static_cast<double>(limit(x, kInputLimit));
    const auto x0 = static_cast<double>(lastInput);
    const auto b = static_cast<double>(limit(bias, kBiasLimit));
    lastInput = static_cast<float>(x1);
    const auto step = x1 - x0;
    if (std::abs(step) < kAdaaMinStep) {
        const auto mid = 0.5 * (x0 + x1);
        return static_cast<float>(0.5 * (curveAt(mid + b) - curveAt(b - mid)));
    }
    // R(x) = 1/2 [G(x+b) + G(b-x)] is the antiderivative of r in x; both ends use the current b.
    const auto r1 = integralAt(x1 + b) + integralAt(b - x1);
    const auto r0 = integralAt(x0 + b) + integralAt(b - x0);
    return static_cast<float>(0.5 * (r1 - r0) / step);
}

float KorenPushPull::direct(float x, float bias) noexcept {
    lastInput = limit(x, kInputLimit);
    const auto u = static_cast<double>(lastInput);
    const auto b = static_cast<double>(limit(bias, kBiasLimit));
    return static_cast<float>(0.5 * (curveAt(u + b) - curveAt(b - u)));
}

} // namespace yinyeng
