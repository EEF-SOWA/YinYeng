#pragma once

#include <cmath>
#include <cstddef>

namespace yinyeng::adaa_detail {

// Even residual constants shared between the analytic definitions and their
// load-time quintic Hermite tables so the two views cannot drift apart.
inline constexpr double kEvenUpper = 0.25;
inline constexpr double kEvenPoly = 0.7;
inline constexpr double kEvenKnee = 0.08;
inline constexpr double kEvenKneeHot = 0.02;

struct AntiderivativePair {
    double first;
    double second;
};

// Soft full-wave rectifier sqrt(t^2 + e^2) - e: even, zero at t = 0, |u| < 1 on [-1, 1].
inline double evenUpper(double t, double e) noexcept {
    return std::sqrt(t * t + e * e) - e;
}

inline AntiderivativePair evenUpperAntiderivatives(double t, double e) noexcept {
    const auto root = std::sqrt(t * t + e * e);
    const auto area = std::asinh(t / e);
    return { 0.5 * (t * root + e * e * area) - e * t,
             0.5 * (root * root * root / 3.0 + e * e * (t * area - root)) - 0.5 * e * t * t };
}

inline double adaaEvenResidual(double t) noexcept {
    const auto t2 = t * t;
    return kEvenPoly * (1.5 * t2 + 0.5 * t2 * t2) + kEvenUpper * evenUpper(t, kEvenKnee);
}

inline AntiderivativePair adaaEvenAntiderivatives(double t) noexcept {
    const auto t2 = t * t;
    const auto upper = evenUpperAntiderivatives(t, kEvenKnee);
    return { kEvenPoly * (0.5 * t2 * t + 0.1 * t2 * t2 * t) + kEvenUpper * upper.first,
             kEvenPoly * (0.125 * t2 * t2 + (t2 * t2 * t2) / 60.0) + kEvenUpper * upper.second };
}

inline double evenHotResidual(double t) noexcept {
    const auto t2 = t * t;
    return kEvenPoly * (1.5 * t2 + 0.5 * t2 * t2) + kEvenUpper * evenUpper(t, kEvenKneeHot);
}

inline AntiderivativePair evenHotAntiderivatives(double t) noexcept {
    const auto t2 = t * t;
    const auto upper = evenUpperAntiderivatives(t, kEvenKneeHot);
    return { kEvenPoly * (0.5 * t2 * t + 0.1 * t2 * t2 * t) + kEvenUpper * upper.first,
             kEvenPoly * (0.125 * t2 * t2 + (t2 * t2 * t2) / 60.0) + kEvenUpper * upper.second };
}

inline double oddShape(double t, double g) noexcept {
    return std::atan(g * t) / g;
}

inline double oddShapeSecondSeries(double u, double u2) noexcept {
    return u * u2 * (1.0 / 3.0 + u2 * (-1.0 / 30.0 + u2 * (1.0 / 105.0 + u2 * (-1.0 / 252.0
                + u2 * (1.0 / 495.0 - u2 / 858.0)))));
}

inline double oddShapeSecondAnalytic(double u) noexcept {
    const auto u2 = u * u;
    const auto core = std::abs(u) < 0.1
        ? oddShapeSecondSeries(u, u2)
        : (u2 - 1.0) * std::atan(u) + u - u * std::log1p(u2);
    return 0.5 * core;
}

inline AntiderivativePair oddShapeAntiderivativesUnit(double u) noexcept {
    const auto u2 = u * u;
    const auto angle = std::atan(u);
    const auto logTerm = std::log1p(u2);
    const auto core = std::abs(u) < 0.1
        ? oddShapeSecondSeries(u, u2)
        : (u2 - 1.0) * angle + u - u * logTerm;
    return { u * angle - 0.5 * logTerm, 0.5 * core };
}

inline double adaaLogCoshAnalytic(double a) noexcept {
    return a - 0.69314718055994531 + std::log1p(std::exp(-2.0 * a));
}

// Quintic Hermite polynomial segment on local s in [0, 1], evaluated with
// Estrin's scheme (3 serial FMA latencies, zero branches/divisions/libm calls).
struct QuinticSegment {
    double c0 = 0.0;
    double c1 = 0.0;
    double c2 = 0.0;
    double c3 = 0.0;
    double c4 = 0.0;
    double c5 = 0.0;

    static QuinticSegment fromEndpoints(double f0, double d0, double dd0,
                                        double f1, double d1, double dd1, double h) noexcept {
        const auto c0 = f0;
        const auto c1 = h * d0;
        const auto c2 = 0.5 * h * h * dd0;
        const auto df = f1 - c0 - c1 - c2;
        const auto dp = h * d1 - c1 - 2.0 * c2;
        const auto dpp = h * h * dd1 - 2.0 * c2;
        return {
            c0, c1, c2,
            10.0 * df - 4.0 * dp + 0.5 * dpp,
            -15.0 * df + 7.0 * dp - dpp,
            6.0 * df - 3.0 * dp + 0.5 * dpp
        };
    }

    inline double eval(double s) const noexcept {
        const auto s2 = s * s;
        return (c0 + c1 * s) + s2 * ((c2 + c3 * s) + s2 * (c4 + c5 * s));
    }
};

// Built once at load time, never on the audio thread.
// All tables match analytic double precision (< 1e-13 abs, ADAA-2 output within ~ -170 dBFS).
struct AdaaTables {
    static constexpr int kOddLowBins = 256;    // [0, 4), h = 1/64
    static constexpr int kOddHighBins = 256;   // [4, 20), h = 1/16
    static constexpr int kEvenBaseLowBins = 32;  // [0, 0.125), h = 1/256
    static constexpr int kEvenBaseHighBins = 96; // [0.125, 1.0], h = 0.875/96
    static constexpr int kEvenHotLowBins = 64;   // [0, 0.125), h = 1/512
    static constexpr int kEvenHotHighBins = 64;  // [0.125, 1.0], h = 0.875/64
    static constexpr int kLogCoshLowBins = 128;  // [0, 4), h = 1/32
    static constexpr int kLogCoshHighBins = 128; // [4, 20), h = 1/8

    QuinticSegment oddLow[kOddLowBins];
    QuinticSegment oddHigh[kOddHighBins];
    QuinticSegment evenBaseLow[kEvenBaseLowBins];
    QuinticSegment evenBaseHigh[kEvenBaseHighBins];
    QuinticSegment evenHotLow[kEvenHotLowBins];
    QuinticSegment evenHotHigh[kEvenHotHighBins];
    QuinticSegment logCoshLow[kLogCoshLowBins];
    QuinticSegment logCoshHigh[kLogCoshHighBins];

    AdaaTables() noexcept {
        auto fill = [](QuinticSegment* dst, int bins, double lo, double hi,
                       auto f2, auto f1, auto f0) noexcept {
            const auto h = (hi - lo) / static_cast<double>(bins);
            for (int i = 0; i < bins; ++i) {
                const auto a = lo + h * static_cast<double>(i);
                const auto b = lo + h * static_cast<double>(i + 1);
                dst[i] = QuinticSegment::fromEndpoints(f2(a), f1(a), f0(a),
                                                       f2(b), f1(b), f0(b), h);
            }
        };

        fill(oddLow, kOddLowBins, 0.0, 4.0,
             [](double u) noexcept { return oddShapeSecondAnalytic(u); },
             [](double u) noexcept { return oddShapeAntiderivativesUnit(u).first; },
             [](double u) noexcept { return std::atan(u); });
        fill(oddHigh, kOddHighBins, 4.0, 20.0,
             [](double u) noexcept { return oddShapeSecondAnalytic(u); },
             [](double u) noexcept { return oddShapeAntiderivativesUnit(u).first; },
             [](double u) noexcept { return std::atan(u); });

        fill(evenBaseLow, kEvenBaseLowBins, 0.0, 0.125,
             [](double t) noexcept { return adaaEvenAntiderivatives(t).second; },
             [](double t) noexcept { return adaaEvenAntiderivatives(t).first; },
             [](double t) noexcept { return adaaEvenResidual(t); });
        fill(evenBaseHigh, kEvenBaseHighBins, 0.125, 1.0,
             [](double t) noexcept { return adaaEvenAntiderivatives(t).second; },
             [](double t) noexcept { return adaaEvenAntiderivatives(t).first; },
             [](double t) noexcept { return adaaEvenResidual(t); });

        fill(evenHotLow, kEvenHotLowBins, 0.0, 0.125,
             [](double t) noexcept { return evenHotAntiderivatives(t).second; },
             [](double t) noexcept { return evenHotAntiderivatives(t).first; },
             [](double t) noexcept { return evenHotResidual(t); });
        fill(evenHotHigh, kEvenHotHighBins, 0.125, 1.0,
             [](double t) noexcept { return evenHotAntiderivatives(t).second; },
             [](double t) noexcept { return evenHotAntiderivatives(t).first; },
             [](double t) noexcept { return evenHotResidual(t); });

        auto lcF2 = [](double a) noexcept { return adaaLogCoshAnalytic(a); };
        auto lcF1 = [](double a) noexcept { return std::tanh(a); };
        auto lcF0 = [](double a) noexcept {
            const auto t = std::tanh(a);
            return 1.0 - t * t;
        };
        fill(logCoshLow, kLogCoshLowBins, 0.0, 4.0, lcF2, lcF1, lcF0);
        fill(logCoshHigh, kLogCoshHighBins, 4.0, 20.0, lcF2, lcF1, lcF0);
    }
};

inline const AdaaTables& tables() noexcept {
    static const AdaaTables instance;
    return instance;
}

inline double fastLogCosh(double t) noexcept {
    const auto a = std::abs(t);
    if (a < 4.0) [[likely]] {
        const auto pos = a * 32.0;
        const auto idx = static_cast<int>(pos);
        return tables().logCoshLow[idx].eval(pos - static_cast<double>(idx));
    }
    if (a < 20.0) {
        const auto pos = (a - 4.0) * 8.0;
        const auto idx = static_cast<int>(pos);
        return tables().logCoshHigh[idx].eval(pos - static_cast<double>(idx));
    }
    // Past a = 20, exp(-2a) < 5e-18, below double machine epsilon.
    return a - 0.69314718055994531;
}

inline double fastOddShapeSecond(double u) noexcept {
    const auto au = std::abs(u);
    if (au < 0.1) {
        const auto u2 = u * u;
        return 0.5 * oddShapeSecondSeries(u, u2);
    }
    if (au < 4.0) [[likely]] {
        const auto pos = au * 64.0;
        const auto idx = static_cast<int>(pos);
        const auto val = tables().oddLow[idx].eval(pos - static_cast<double>(idx));
        return std::copysign(val, u);
    }
    if (au < 20.0) {
        const auto pos = (au - 4.0) * 16.0;
        const auto idx = static_cast<int>(pos);
        const auto val = tables().oddHigh[idx].eval(pos - static_cast<double>(idx));
        return std::copysign(val, u);
    }
    return oddShapeSecondAnalytic(u);
}

inline double fastEvenBaseSecond(double t) noexcept {
    const auto at = std::abs(t);
    if (at < 0.125) {
        const auto pos = at * 256.0;
        const auto idx = static_cast<int>(pos);
        return tables().evenBaseLow[idx].eval(pos - static_cast<double>(idx));
    }
    if (at < 1.0) [[likely]] {
        constexpr double kScale = static_cast<double>(AdaaTables::kEvenBaseHighBins) / 0.875;
        const auto pos = (at - 0.125) * kScale;
        const auto idx = static_cast<int>(pos);
        return tables().evenBaseHigh[idx].eval(pos - static_cast<double>(idx));
    }
    return adaaEvenAntiderivatives(at).second;
}

inline double fastEvenHotSecond(double t) noexcept {
    const auto at = std::abs(t);
    if (at < 0.125) {
        const auto pos = at * 512.0;
        const auto idx = static_cast<int>(pos);
        return tables().evenHotLow[idx].eval(pos - static_cast<double>(idx));
    }
    if (at < 1.0) [[likely]] {
        constexpr double kScale = static_cast<double>(AdaaTables::kEvenHotHighBins) / 0.875;
        const auto pos = (at - 0.125) * kScale;
        const auto idx = static_cast<int>(pos);
        return tables().evenHotHigh[idx].eval(pos - static_cast<double>(idx));
    }
    return evenHotAntiderivatives(at).second;
}

} // namespace yinyeng::adaa_detail
