#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace yinyeng {

namespace fast_math_detail {
inline constexpr float kInvLn2 = 1.4426950408889634f;
inline constexpr float kLn2 = 0.6931471805599453f;

// Degree-7 Taylor series of e^x on [-ln2/2, ln2/2], max relative error < 2e-7.
inline float expTaylor(float x) noexcept {
    return 1.0f + x * (1.0f + x * (0.5f + x * (1.0f / 6.0f
        + x * (1.0f / 24.0f + x * (1.0f / 120.0f + x * (1.0f / 720.0f + x * (1.0f / 5040.0f)))))));
}

inline float expScale(int exponent) noexcept {
    return std::bit_cast<float>(static_cast<std::uint32_t>(exponent) << 23);
}
} // namespace fast_math_detail

// exp(-u) for u >= 0 via range reduction to [-ln2/2, ln2/2].
// Max relative error is under 2e-7; only used by fastTanh.
inline float fastExpNeg(float u) noexcept {
    if (u > 88.0f)
        return 0.0f;
    const auto n = static_cast<int>(u * fast_math_detail::kInvLn2 + 0.5f);
    if (n >= 127)
        return 0.0f;
    const auto x = static_cast<float>(n) * fast_math_detail::kLn2 - u;
    return fast_math_detail::expTaylor(x) * fast_math_detail::expScale(127 - n);
}

// General exp(u) for moderate real u (e.g. analog-finish cutoff glide in [0, 2]).
// Max relative error under 2e-7 across [-80, 80].
inline float fastExp(float u) noexcept {
    if (u < -87.0f)
        return 0.0f;
    if (u > 88.0f)
        return std::exp(u);
    const auto scaled = u * fast_math_detail::kInvLn2;
    const auto n = static_cast<int>(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
    const auto x = u - static_cast<float>(n) * fast_math_detail::kLn2;
    return fast_math_detail::expTaylor(x) * fast_math_detail::expScale(127 + n);
}

// Scalar tanh approximation: Pade [7/6] below 2 and an exp tail above it.
// Odd-symmetric, exact at zero and saturated beyond 9. Max abs error ~1e-7,
// well inside the tanhIntervalMean accuracy contract and ~5x faster than libm.
inline float fastTanh(float x) noexcept {
    const auto ax = std::abs(x);
    if (ax >= 9.0f)
        return x > 0.0f ? 1.0f : -1.0f;
    if (ax >= 2.0f) {
        const auto y = fastExpNeg(2.0f * ax);
        const auto value = 1.0f - 2.0f * y / (1.0f + y);
        return x < 0.0f ? -value : value;
    }
    const auto z = x * x;
    const auto p = x * (135135.0f + z * (17325.0f + z * (378.0f + z)));
    const auto q = 135135.0f + z * (62370.0f + z * (3150.0f + 28.0f * z));
    return p / q;
}

// Clamped x^1.1 on (0, 1] returning [0.15, 1.0], matching clamp(pow(x, 1.1f), 0.15f, 1.0f).
// Fits (sqrt(x))^2.2 in s = sqrt(x) - 1 on [0.175, 1.0]: max abs error 3e-7, exact at 1.0.
inline float fastPow11Clamped(float x) noexcept {
    if (x >= 1.0f)
        return 1.0f;
    // 0.15^(1/1.1) = 0.178234615...; anything below clamps straight to 0.15.
    if (x <= 0.17823462f)
        return 0.15f;
    const auto s = std::sqrt(x) - 1.0f;
    const auto s2 = s * s;
    const auto poly = (2.19999981e+00f + 1.31998336e+00f * s)
        + s2 * ((8.77175629e-02f - 1.94566045e-02f * s)
                + s2 * (9.03489010e-04f - 9.56044253e-03f * s));
    return std::clamp(1.0f + s * poly, 0.15f, 1.0f);
}

} // namespace yinyeng
