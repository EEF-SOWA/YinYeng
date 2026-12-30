#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>

#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    #define YINYENG_OS_NEON 1
    #include <arm_neon.h>
#else
    #define YINYENG_OS_NEON 0
#endif

namespace yinyeng {

// Frequency-aware polyphase half-band FIR tap sets matching the exact 51 / 47 / 35
// sample latency contract of YinYeng's three quality tiers while maximising stopband
// rejection for each stage's actual alias-back band:
//   - Stage 0 Eco  (N=51, fs<->2fs):  Kaiser beta=6.6 -> -63.7 dB edge, -106.5 dB @42kHz
//   - Stage 0 Full (N=71, fs<->2fs):  Kaiser beta=9.1 -> -90.7 dB edge, -127.2 dB @42kHz, 0.00025 dB ripple
//   - Stage 1      (N=47, 2fs<->4fs): Remez pb<=0.230pi -> -187.7 dB stopband, <1e-6 dB ripple
//   - Stage 2      (N=35, 4fs<->8fs): Kaiser beta=16    -> -148.7 dB stopband, <1e-6 dB ripple
// All tap sets are exactly symmetric with sum(hHalf) == 0.25 (unity DC gain).
namespace oversampler_taps {

struct Stage0Eco51 {
    static constexpr int N = 51;
    static constexpr int L = 26;
    static constexpr int p = 12;
    static constexpr int eCap = 16;
    static constexpr double hHalf[13] = {
         1.09252913665387397e-04, -4.17623567907567323e-04,  1.02752286647851470e-03, -2.08930199967102435e-03,
         3.79204550949359181e-03, -6.37534265182445898e-03,  1.01589698896891005e-02, -1.56163713818209642e-02,
         2.35616132521044228e-02, -3.56752482621826711e-02,  5.63110786975279110e-02, -1.01543364512596337e-01,
         3.16756769247044101e-01
    };
};

struct Stage0Full71 {
    static constexpr int N = 71;
    static constexpr int L = 36;
    static constexpr int p = 17;
    static constexpr int eCap = 32;
    static constexpr double hHalf[18] = {
        -7.56785338231206693e-06,  4.02090391641947423e-05, -1.17335001390405532e-04,  2.70849448639546068e-04,
        -5.45004258470704666e-04,  9.98187323461714434e-04, -1.70465718896878750e-03,  2.75673676090327710e-03,
        -4.26862272789158437e-03,  6.38416729504530378e-03, -9.29344394943796073e-03,  1.32685380239133781e-02,
        -1.87436102034528075e-02,  2.65079154987346403e-02, -3.82362336961334440e-02,  5.82979182253723846e-02,
        -1.02803789576970173e-01,  3.17195742840863770e-01
    };
};

struct Stage1Full47 {
    static constexpr int N = 47;
    static constexpr int L = 24;
    static constexpr int p = 11;
    static constexpr int eCap = 16;
    static constexpr double hHalf[12] = {
        -2.17461603368700056e-07,  3.17755556813776064e-06, -2.38420491490934761e-05,  1.21993395268743757e-04,
        -4.77367482211582702e-04,  1.52162475992639358e-03, -4.11951905693196986e-03,  9.79004075056895406e-03,
        -2.11041361571275600e-02,  4.31791037901583033e-02, -9.23372233900077166e-02,  3.13446365345540823e-01
    };
};

struct Stage2Full35 {
    static constexpr int N = 35;
    static constexpr int L = 18;
    static constexpr int p = 8;
    static constexpr int eCap = 16;
    static constexpr double hHalf[9] = {
         2.09571764533618087e-08, -6.54601280754785590e-06,  1.03580102535312104e-04, -7.42613826934925090e-04,
         3.39860956573386809e-03, -1.15307991731151867e-02,  3.21014682821946298e-02, -8.32085628993000370e-02,
         3.09884843004517463e-01
    };
};

} // namespace oversampler_taps

// Stereo 2x polyphase half-band FIR stage with fixed inline storage (0 heap allocations)
// and 2-lane double SIMD (NEON float64x2_t on arm64) so both channels evaluate together.
template <typename Taps>
struct HalfBand2xStereo {
    static constexpr int L = Taps::L;
    static constexpr int halfL = L / 2;
    static constexpr int eCap = Taps::eCap;
    static_assert(L % 2 == 0);
    static_assert((eCap & (eCap - 1)) == 0);
    static_assert(Taps::p < eCap);
    static_assert(Taps::p + 2 < L);

#if YINYENG_OS_NEON
    using Vec2 = float64x2_t;
    static inline Vec2 zero() noexcept { return vdupq_n_f64(0.0); }
    static inline Vec2 make(double l, double r) noexcept {
        const double vals[2] = { l, r };
        return vld1q_f64(vals);
    }
    static inline Vec2 add(Vec2 a, Vec2 b) noexcept { return vaddq_f64(a, b); }
    static inline Vec2 scale(Vec2 a, double s) noexcept { return vmulq_n_f64(a, s); }
    static inline Vec2 fma(Vec2 acc, Vec2 v, double s) noexcept { return vfmaq_n_f64(acc, v, s); }
    static inline double lane0(Vec2 v) noexcept { return vgetq_lane_f64(v, 0); }
    static inline double lane1(Vec2 v) noexcept { return vgetq_lane_f64(v, 1); }
#else
    struct alignas(16) Vec2 { double l = 0.0; double r = 0.0; };
    static inline Vec2 zero() noexcept { return { 0.0, 0.0 }; }
    static inline Vec2 make(double l, double r) noexcept { return { l, r }; }
    static inline Vec2 add(Vec2 a, Vec2 b) noexcept { return { a.l + b.l, a.r + b.r }; }
    static inline Vec2 scale(Vec2 a, double s) noexcept { return { a.l * s, a.r * s }; }
    static inline Vec2 fma(Vec2 acc, Vec2 v, double s) noexcept { return { acc.l + v.l * s, acc.r + v.r * s }; }
    static inline double lane0(Vec2 v) noexcept { return v.l; }
    static inline double lane1(Vec2 v) noexcept { return v.r; }
#endif

    // Mirrored circular delay line: contiguous folded window with zero wrap branches.
    alignas(16) std::array<Vec2, static_cast<std::size_t>(2 * L)> dl {};
    alignas(16) std::array<Vec2, static_cast<std::size_t>(eCap)> eBuf {};
    int w = 0;
    int ew = 0;

    void reset() noexcept {
        dl.fill(zero());
        eBuf.fill(zero());
        w = 0;
        ew = 0;
    }

    inline void push(Vec2 x) noexcept {
        dl[static_cast<std::size_t>(w)] = x;
        dl[static_cast<std::size_t>(w + L)] = x;
        w = (w + 1 < L) ? w + 1 : 0;
    }

    inline Vec2 at(int age) const noexcept {
        return dl[static_cast<std::size_t>(w - 1 - age + L)];
    }

    inline Vec2 folded() const noexcept {
        const Vec2* fwd = dl.data() + static_cast<std::size_t>(w);
        const Vec2* bwd = dl.data() + static_cast<std::size_t>(w - 1 + L);
        Vec2 a0 = zero(), a1 = zero(), a2 = zero(), a3 = zero();
        int i = 0;
        for (; i + 3 < halfL; i += 4) {
            a0 = fma(a0, add(fwd[i],     bwd[-i]),       Taps::hHalf[i]);
            a1 = fma(a1, add(fwd[i + 1], bwd[-(i + 1)]), Taps::hHalf[i + 1]);
            a2 = fma(a2, add(fwd[i + 2], bwd[-(i + 2)]), Taps::hHalf[i + 2]);
            a3 = fma(a3, add(fwd[i + 3], bwd[-(i + 3)]), Taps::hHalf[i + 3]);
        }
        Vec2 acc = add(add(a0, a1), add(a2, a3));
        for (; i < halfL; ++i)
            acc = fma(acc, add(fwd[i], bwd[-i]), Taps::hHalf[i]);
        return acc;
    }

    inline void upBlock(const float* inL, const float* inR, int n, float* outL, float* outR) noexcept {
        for (int i = 0; i < n; ++i) {
            push(make(static_cast<double>(inL[i]), static_cast<double>(inR[i])));
            const Vec2 e = at(Taps::p + 1);
            const Vec2 o = scale(folded(), 2.0);
            outL[2 * i]     = static_cast<float>(lane0(e));
            outL[2 * i + 1] = static_cast<float>(lane0(o));
            outR[2 * i]     = static_cast<float>(lane1(e));
            outR[2 * i + 1] = static_cast<float>(lane1(o));
        }
    }

    inline void downBlock(const float* inL, const float* inR, int n, float* outL, float* outR) noexcept {
        for (int i = 0; i < n; ++i) {
            const Vec2 e = make(static_cast<double>(inL[2 * i]),     static_cast<double>(inR[2 * i]));
            const Vec2 o = make(static_cast<double>(inL[2 * i + 1]), static_cast<double>(inR[2 * i + 1]));
            push(o);
            eBuf[static_cast<std::size_t>(ew)] = e;
            const Vec2 ed = scale(eBuf[static_cast<std::size_t>((ew - Taps::p + eCap) & (eCap - 1))], 0.5);
            ew = (ew + 1) & (eCap - 1);
            const Vec2 y = add(ed, folded());
            outL[i] = static_cast<float>(lane0(y));
            outR[i] = static_cast<float>(lane1(y));
        }
    }
};

// Shared transient mid-rate scratch buffers owned once by the processor (never per quality tier).
struct OversamplerScratch {
    float* tmp2xL = nullptr;  // >= 2 * maxChunk
    float* tmp2xR = nullptr;  // >= 2 * maxChunk
    float* tmp4xL = nullptr;  // >= 4 * maxChunk
    float* tmp4xR = nullptr;  // >= 4 * maxChunk
};

// Base interface so each quality tier stores only the FIR stages it can actually execute.
class StereoOversamplerBase {
public:
    virtual ~StereoOversamplerBase() = default;
    virtual void setActiveStages(std::size_t stages) noexcept = 0;
    virtual void reset() noexcept = 0;
    virtual double latencySamples() const noexcept = 0;
    virtual void up(const float* inL, const float* inR, int n,
                    float* outL, float* outR, const OversamplerScratch& scratch) noexcept = 0;
    virtual void down(const float* inL, const float* inR, float* outL, float* outR,
                      int n, const OversamplerScratch& scratch) noexcept = 0;
};

template <std::size_t MaxStages>
class StereoOversampler;

template <>
class StereoOversampler<1> final : public StereoOversamplerBase {
public:
    void setActiveStages(std::size_t) noexcept override {}
    void reset() noexcept override { up0.reset(); down0.reset(); }
    double latencySamples() const noexcept override {
        return static_cast<double>(oversampler_taps::Stage0Eco51::N - 1) * 0.5;
    }
    void up(const float* inL, const float* inR, int n,
            float* outL, float* outR, const OversamplerScratch&) noexcept override {
        up0.upBlock(inL, inR, n, outL, outR);
    }
    void down(const float* inL, const float* inR, float* outL, float* outR,
              int n, const OversamplerScratch&) noexcept override {
        down0.downBlock(inL, inR, n, outL, outR);
    }

private:
    HalfBand2xStereo<oversampler_taps::Stage0Eco51> up0, down0;
};

template <>
class StereoOversampler<2> final : public StereoOversamplerBase {
public:
    void setActiveStages(std::size_t stages) noexcept override {
        activeStages_ = std::clamp<std::size_t>(stages, 1, 2);
    }
    void reset() noexcept override {
        up0.reset(); down0.reset();
        up1.reset(); down1.reset();
    }
    double latencySamples() const noexcept override {
        double l = static_cast<double>(oversampler_taps::Stage0Full71::N - 1) * 0.5;
        if (activeStages_ >= 2)
            l += static_cast<double>(oversampler_taps::Stage1Full47::N - 1) * 0.25;
        return l;
    }
    void up(const float* inL, const float* inR, int n,
            float* outL, float* outR, const OversamplerScratch& scratch) noexcept override {
        if (activeStages_ == 1) {
            up0.upBlock(inL, inR, n, outL, outR);
            return;
        }
        up0.upBlock(inL, inR, n, scratch.tmp2xL, scratch.tmp2xR);
        up1.upBlock(scratch.tmp2xL, scratch.tmp2xR, n << 1, outL, outR);
    }
    void down(const float* inL, const float* inR, float* outL, float* outR,
              int n, const OversamplerScratch& scratch) noexcept override {
        if (activeStages_ == 1) {
            down0.downBlock(inL, inR, n, outL, outR);
            return;
        }
        down1.downBlock(inL, inR, n << 1, scratch.tmp2xL, scratch.tmp2xR);
        down0.downBlock(scratch.tmp2xL, scratch.tmp2xR, n, outL, outR);
    }

private:
    std::size_t activeStages_ = 2;
    HalfBand2xStereo<oversampler_taps::Stage0Full71> up0, down0;
    HalfBand2xStereo<oversampler_taps::Stage1Full47> up1, down1;
};

template <>
class StereoOversampler<3> final : public StereoOversamplerBase {
public:
    void setActiveStages(std::size_t stages) noexcept override {
        activeStages_ = std::clamp<std::size_t>(stages, 1, 3);
    }
    void reset() noexcept override {
        up0.reset(); down0.reset();
        up1.reset(); down1.reset();
        up2.reset(); down2.reset();
    }
    double latencySamples() const noexcept override {
        double l = static_cast<double>(oversampler_taps::Stage0Full71::N - 1) * 0.5;
        if (activeStages_ >= 2)
            l += static_cast<double>(oversampler_taps::Stage1Full47::N - 1) * 0.25;
        if (activeStages_ >= 3)
            l += static_cast<double>(oversampler_taps::Stage2Full35::N - 1) * 0.125;
        return l;
    }
    void up(const float* inL, const float* inR, int n,
            float* outL, float* outR, const OversamplerScratch& scratch) noexcept override {
        if (activeStages_ == 1) {
            up0.upBlock(inL, inR, n, outL, outR);
            return;
        }
        if (activeStages_ == 2) {
            up0.upBlock(inL, inR, n, scratch.tmp2xL, scratch.tmp2xR);
            up1.upBlock(scratch.tmp2xL, scratch.tmp2xR, n << 1, outL, outR);
            return;
        }
        up0.upBlock(inL, inR, n, scratch.tmp2xL, scratch.tmp2xR);
        up1.upBlock(scratch.tmp2xL, scratch.tmp2xR, n << 1, scratch.tmp4xL, scratch.tmp4xR);
        up2.upBlock(scratch.tmp4xL, scratch.tmp4xR, n << 2, outL, outR);
    }
    void down(const float* inL, const float* inR, float* outL, float* outR,
              int n, const OversamplerScratch& scratch) noexcept override {
        if (activeStages_ == 1) {
            down0.downBlock(inL, inR, n, outL, outR);
            return;
        }
        if (activeStages_ == 2) {
            down1.downBlock(inL, inR, n << 1, scratch.tmp2xL, scratch.tmp2xR);
            down0.downBlock(scratch.tmp2xL, scratch.tmp2xR, n, outL, outR);
            return;
        }
        down2.downBlock(inL, inR, n << 2, scratch.tmp4xL, scratch.tmp4xR);
        down1.downBlock(scratch.tmp4xL, scratch.tmp4xR, n << 1, scratch.tmp2xL, scratch.tmp2xR);
        down0.downBlock(scratch.tmp2xL, scratch.tmp2xR, n, outL, outR);
    }

private:
    std::size_t activeStages_ = 3;
    HalfBand2xStereo<oversampler_taps::Stage0Full71> up0, down0;
    HalfBand2xStereo<oversampler_taps::Stage1Full47> up1, down1;
    HalfBand2xStereo<oversampler_taps::Stage2Full35> up2, down2;
};

} // namespace yinyeng
