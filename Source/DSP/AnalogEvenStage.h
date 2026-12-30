#pragma once

// ABI-sensitive: this definition changes the size of AnalogEvenStage and of
// every type that contains one (HarmonicEngine, Processor). All translation
// units that include this header MUST see the same value, and the value must
// match the one the linked YinYengDSP library was compiled with — CMake
// propagates it PUBLICly, but consumers linking the library manually must
// define it consistently themselves. The fallback below exists only so the
// header stays self-contained; it is not a safe default to mix.
#ifndef YINYENG_ENABLE_WDF
#define YINYENG_ENABLE_WDF 0
#endif

#include <algorithm>
#include <cmath>

#include "DSP/FastMath.h"

#if YINYENG_ENABLE_WDF
#include <chowdsp_wdf/chowdsp_wdf.h>
#endif

namespace yinyeng {

#if YINYENG_ENABLE_WDF
// C1-continuous 16-byte-aligned cubic Hermite LUT for Wright Omega W(e^x) on [-16, 32],
// built once at load time (3 KiB). Early zero exit below -16 (twoVt * exp(-16) < 6e-9)
// keeps reverse-biased samples 1-cycle fast while cutting error from omega3's 0.264 to 1.4e-6.
struct WrightOmegaLut {
    struct alignas(16) Segment {
        float c0 = 0.0f, c1 = 0.0f, c2 = 0.0f, c3 = 0.0f;
        inline float eval(float s) const noexcept {
            return (c0 + c1 * s) + (s * s) * (c2 + c3 * s);
        }
    };

    static constexpr double kLo = -16.0;
    static constexpr double kHi = 32.0;
    static constexpr int kBins = 192; // exact power-of-two step h = 0.25
    static constexpr double kStep = (kHi - kLo) / static_cast<double>(kBins);
    static constexpr float kInvStep = static_cast<float>(1.0 / kStep);

    Segment segments[kBins];

    static double solveExact(double x) noexcept {
        double w = x < -2.0 ? std::exp(x)
                 : x < 1.0  ? 0.56714329040978387 * std::exp(0.65 * x)
                            : x - std::log(x) + std::log(x) / x;
        for (int iter = 0; iter < 8; ++iter) {
            const double r = w + std::log(w) - x;
            const double wp1 = w + 1.0;
            const double step = r * w / (wp1 - r * (w + 2.0) / (2.0 * wp1));
            w -= step;
            if (std::abs(step) <= 1.0e-15 * std::max(1.0, w))
                break;
        }
        return w;
    }

    WrightOmegaLut() noexcept {
        for (int i = 0; i < kBins; ++i) {
            const double a = kLo + kStep * static_cast<double>(i);
            const double b = a + kStep;
            const double f0 = solveExact(a), f1 = solveExact(b);
            const double d0 = f0 / (1.0 + f0), d1 = f1 / (1.0 + f1);
            const double df = f1 - f0;
            segments[i] = {
                static_cast<float>(f0),
                static_cast<float>(kStep * d0),
                static_cast<float>(3.0 * df - kStep * (2.0 * d0 + d1)),
                static_cast<float>(-2.0 * df + kStep * (d0 + d1))
            };
        }
    }
};

inline const WrightOmegaLut kWrightOmegaLut;

struct SmoothOmega {
    static inline float omega(float x) noexcept {
        if (!(x >= static_cast<float>(WrightOmegaLut::kLo)))
            return 0.0f;
        if (x < static_cast<float>(WrightOmegaLut::kHi)) [[likely]] {
            const float pos = (x - static_cast<float>(WrightOmegaLut::kLo)) * WrightOmegaLut::kInvStep;
            const int idx = static_cast<int>(pos);
            if (idx < WrightOmegaLut::kBins) [[likely]]
                return kWrightOmegaLut.segments[idx].eval(pos - std::floor(pos));
        }
        const float l = std::log(x);
        float w = x - l + l / x;
        w -= (w + std::log(w) - x) * w / (w + 1.0f);
        return w;
    }
};
#endif

// A bounded WDF circuit used as one colour component of the YANG residual.
// The diode remains the nonlinear root, while the source coupling capacitor
// and plate/load shunt retain the state that a static clipper cannot represent.
class AnalogEvenStage {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    inline float process(float input) noexcept {
#if YINYENG_ENABLE_WDF
        const auto safeInput = std::abs(input) <= 1.0f
            ? input
            : (std::isfinite(input) ? std::copysign(1.0f, input) : 0.0f);
        // Digital silence must stay bit-silent. The WDF diode's Newton solver
        // floors at ~1e-9 residual even with a zero-voltage source, so a circuit
        // at rest short-circuits exact zero instead of leaking a constant
        // yang-scaled offset into the wet path (measured -2.8e-11 at the output).
        // After a signal the coupling capacitor still holds ~2.6e-3 of residual
        // (220k x 10 uF, ~2.2 s), so the circuit keeps running until that charge
        // is gone; cutting it earlier dropped the offset as an audible step.
        if (safeInput == 0.0f && atRest)
            return 0.0f;
        // A physical single diode is asymmetric, but YANG's public contract is
        // even-symmetric. Feed the magnitude once: the circuit state advances
        // once per sample and the transfer stays mathematically even.
        // Smooth |x| removes the C0 kink at zero while preserving exact even symmetry and exact zero at silence.
        constexpr float kSmoothEps = 0.05f;
        const auto magnitude = std::sqrt(safeInput * safeInput + kSmoothEps * kSmoothEps) - kSmoothEps;
        source.setVoltage(magnitude);
        diode.incident(inverter.reflected());
        inverter.incident(diode.reflected());
        const auto evenResidual = chowdsp::wdft::voltage<float>(diode) - magnitude;
        atRest = safeInput == 0.0f && std::abs(evenResidual) < 1.0e-7f;
        if (atRest)
            return 0.0f;
        return std::clamp(evenResidual, -1.0f, 1.0f);
#else
        static_cast<void>(input);
        return 0.0f;
#endif
    }

    // Stereo pair evaluation: computes both smooth |x| roots in one NEON vsqrt_f32
    // and interleaves the two independent WDF trees for instruction-level parallelism.
    static inline void processStereo(AnalogEvenStage& left, AnalogEvenStage& right,
                                     float inputL, float inputR,
                                     float& outL, float& outR) noexcept {
#if YINYENG_ENABLE_WDF
        const auto safeL = std::abs(inputL) <= 1.0f
            ? inputL
            : (std::isfinite(inputL) ? std::copysign(1.0f, inputL) : 0.0f);
        const auto safeR = std::abs(inputR) <= 1.0f
            ? inputR
            : (std::isfinite(inputR) ? std::copysign(1.0f, inputR) : 0.0f);
        if (safeL == 0.0f && left.atRest && safeR == 0.0f && right.atRest) [[unlikely]] {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }
        constexpr float kSmoothEps = 0.05f;
        constexpr float kSmoothEps2 = kSmoothEps * kSmoothEps;
#if YINYENG_DSP_NEON
        const float sArr[2] = { safeL, safeR };
        const float32x2_t sv = vld1_f32(sArr);
        const float32x2_t magV = vsub_f32(vsqrt_f32(vfma_f32(vdup_n_f32(kSmoothEps2), sv, sv)),
                                          vdup_n_f32(kSmoothEps));
        const float magL = vget_lane_f32(magV, 0);
        const float magR = vget_lane_f32(magV, 1);
#else
        const float magL = std::sqrt(safeL * safeL + kSmoothEps2) - kSmoothEps;
        const float magR = std::sqrt(safeR * safeR + kSmoothEps2) - kSmoothEps;
#endif
        left.source.setVoltage(magL);
        right.source.setVoltage(magR);
        const float refL = left.inverter.reflected();
        const float refR = right.inverter.reflected();
        left.diode.incident(refL);
        right.diode.incident(refR);
        const float dRefL = left.diode.reflected();
        const float dRefR = right.diode.reflected();
        left.inverter.incident(dRefL);
        right.inverter.incident(dRefR);
        const float resL = chowdsp::wdft::voltage<float>(left.diode) - magL;
        const float resR = chowdsp::wdft::voltage<float>(right.diode) - magR;
        left.atRest = safeL == 0.0f && std::abs(resL) < 1.0e-7f;
        right.atRest = safeR == 0.0f && std::abs(resR) < 1.0e-7f;
        outL = left.atRest ? 0.0f : std::clamp(resL, -1.0f, 1.0f);
        outR = right.atRest ? 0.0f : std::clamp(resR, -1.0f, 1.0f);
#else
        static_cast<void>(left); static_cast<void>(right);
        static_cast<void>(inputL); static_cast<void>(inputR);
        outL = 0.0f;
        outR = 0.0f;
#endif
    }

    // Per-channel circuit-tolerance detune for the YANG path. factor scales
    // the diode saturation current and compensates the source resistance so
    // the conduction knee shifts like a real runout component. factor == 1
    // restores the reference circuit.
    void setComponentTolerance(float factor) noexcept;

private:
#if YINYENG_ENABLE_WDF
    using VoltageSource = chowdsp::wdft::ResistiveVoltageSourceT<float>;
    using CouplingNetwork = chowdsp::wdft::ResistorCapacitorSeriesT<float>;
    using SourceBranch = chowdsp::wdft::WDFSeriesT<float, VoltageSource, CouplingNetwork>;
    using PlateLoad = chowdsp::wdft::ResistorCapacitorParallelT<float>;
    using GridNode = chowdsp::wdft::WDFParallelT<float, SourceBranch, PlateLoad>;
    using Inverter = chowdsp::wdft::PolarityInverterT<float, GridNode>;
    using Diode = chowdsp::wdft::DiodeT<float, Inverter, chowdsp::wdft::DiodeQuality::Best, SmoothOmega>;

    VoltageSource source { 4700.0f };
    // 10 uF coupling capacitor with the source resistance gives a physical
    // low-frequency operating-point boundary without a second processor pole.
    CouplingNetwork coupling { 0.0f, 10.0e-6f };
    SourceBranch sourceBranch { source, coupling };
    // A high-value grid/plate load with a small parasitic capacitance provides
    // a frequency-dependent load at the nonlinear node.
    PlateLoad plateLoad { 220000.0f, 220.0e-12f };
    GridNode gridNode { sourceBranch, plateLoad };
    Inverter inverter { gridNode };
    Diode diode { inverter, 2.52e-9f, 25.85e-3f, 1.0f };
    // True while the circuit holds no residual charge, so exact-zero input
    // can skip it without a discontinuity.
    bool atRest = true;
#endif
};

} // namespace yinyeng