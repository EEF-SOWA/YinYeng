#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    #define YINYENG_DSP_NEON 1
    #include <arm_neon.h>
#else
    #define YINYENG_DSP_NEON 0
#endif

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

// Inline log1p(x) for x >= 0: avoids libm calls on the audio hot path.
// Max relative error < 1e-6 across [0, 1e6], exact 0 at <= 0 or NaN.
inline float fastLog1p(float x) noexcept {
    if (!(x > 0.0f))
        return 0.0f;
    if (!std::isfinite(x)) [[unlikely]]
        return x;
    if (x < 0.0625f) {
        // Direct alternating series avoids cancellation near 0.
        return x * (1.0f + x * (-0.5f + x * (1.0f / 3.0f + x * (-0.25f + x * 0.2f))));
    }
    const float u = 1.0f + x;
    const auto bits = std::bit_cast<std::uint32_t>(u);
    // Reduce u = 2^e * m with m in [sqrt(0.5), sqrt(2)] so t = (m-1)/(m+1) in [-0.1716, 0.1716].
    const auto biased = bits + 0x004AFB0Du; // round((2 - sqrt(2)) * 2^23)
    const int e = static_cast<int>(biased >> 23) - 127;
    const auto mBits = (bits & 0x007FFFFFu) | ((bits - (static_cast<std::uint32_t>(e) << 23)) & 0x7F800000u);
    const float m = std::bit_cast<float>(mBits);
    const float t = (m - 1.0f) / (m + 1.0f);
    const float t2 = t * t;
    const float lnM = 2.0f * t * (1.0f + t2 * (1.0f / 3.0f + t2 * (0.2f + t2 * (1.0f / 7.0f))));
    return static_cast<float>(e) * fast_math_detail::kLn2 + lnM;
}

#if YINYENG_DSP_NEON
// 2-lane NEON tanh: single Pade [7/6] vector divide when both lanes are in (-2, 2) (~95% of samples).
inline float32x2_t fastTanh2(float32x2_t x) noexcept {
    const float32x2_t ax = vabs_f32(x);
    if (vmaxv_f32(ax) < 2.0f) [[likely]] {
        const float32x2_t z = vmul_f32(x, x);
        float32x2_t p = vadd_f32(vdup_n_f32(378.0f), z);
        p = vfma_f32(vdup_n_f32(17325.0f), z, p);
        p = vfma_f32(vdup_n_f32(135135.0f), z, p);
        p = vmul_f32(x, p);
        float32x2_t q = vfma_f32(vdup_n_f32(3150.0f), z, vdup_n_f32(28.0f));
        q = vfma_f32(vdup_n_f32(62370.0f), z, q);
        q = vfma_f32(vdup_n_f32(135135.0f), z, q);
        return vdiv_f32(p, q);
    }
    const float out[2] = { fastTanh(vget_lane_f32(x, 0)), fastTanh(vget_lane_f32(x, 1)) };
    return vld1_f32(out);
}

// 4-lane NEON tanh: evaluates all four stereo triode tanh terms in one vector divide.
inline float32x4_t fastTanh4(float32x4_t x) noexcept {
    const float32x4_t ax = vabsq_f32(x);
    if (vmaxvq_f32(ax) < 2.0f) [[likely]] {
        const float32x4_t z = vmulq_f32(x, x);
        float32x4_t p = vaddq_f32(vdupq_n_f32(378.0f), z);
        p = vfmaq_f32(vdupq_n_f32(17325.0f), z, p);
        p = vfmaq_f32(vdupq_n_f32(135135.0f), z, p);
        p = vmulq_f32(x, p);
        float32x4_t q = vfmaq_f32(vdupq_n_f32(3150.0f), z, vdupq_n_f32(28.0f));
        q = vfmaq_f32(vdupq_n_f32(62370.0f), z, q);
        q = vfmaq_f32(vdupq_n_f32(135135.0f), z, q);
        return vdivq_f32(p, q);
    }
    const float out[4] = {
        fastTanh(vgetq_lane_f32(x, 0)),
        fastTanh(vgetq_lane_f32(x, 1)),
        fastTanh(vgetq_lane_f32(x, 2)),
        fastTanh(vgetq_lane_f32(x, 3))
    };
    return vld1q_f32(out);
}

inline float32x2_t tanhIntervalMean2(float32x2_t mid, float32x2_t span) noexcept {
    const float32x2_t v = fastTanh2(mid);
    const float32x2_t oneMinusV2 = vfms_f32(vdup_n_f32(1.0f), v, v);
    const float32x2_t corr = vmul_f32(vmul_f32(v, oneMinusV2),
                                      vmul_f32(vmul_f32(span, span), vdup_n_f32(1.0f / 12.0f)));
    return vsub_f32(v, corr);
}

inline float32x4_t tanhIntervalMean4(float32x4_t mid, float32x4_t span) noexcept {
    const float32x4_t v = fastTanh4(mid);
    const float32x4_t oneMinusV2 = vfmsq_f32(vdupq_n_f32(1.0f), v, v);
    const float32x4_t corr = vmulq_f32(vmulq_f32(v, oneMinusV2),
                                       vmulq_f32(vmulq_f32(span, span), vdupq_n_f32(1.0f / 12.0f)));
    return vsubq_f32(v, corr);
}
#endif

} // namespace yinyeng
