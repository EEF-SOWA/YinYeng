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

#if YINYENG_ENABLE_WDF
#include <chowdsp_wdf/chowdsp_wdf.h>
#endif

namespace yinyeng {

#if YINYENG_ENABLE_WDF
// chowdsp's omega3 with its regions branched instead of evaluated on both sides and selected. omega4's
// exp/divide refinement sat on the circuit's sample-to-sample chain (~7% of default CPU) and moved the
// output by only -66 to -81 dB re signal, harmonic levels within 0.2 dB.
struct BranchedOmega {
    static inline float omega(float x) noexcept {
        using namespace chowdsp::Omega;
        constexpr auto x1 = -3.341459552768620f;
        if (x < x1)
            return 0.0f;
        constexpr auto a = -1.314293149877800e-3f;
        constexpr auto b = 4.775931364975583e-2f;
        constexpr auto c = 3.631952663804445e-1f;
        constexpr auto d = 6.313183464296682e-1f;
        return x < 8.0f ? estrin<3>({ a, b, c, d }, x) : x - log_approx<float>(x);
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
    using Diode = chowdsp::wdft::DiodeT<float, Inverter, chowdsp::wdft::DiodeQuality::Best, BranchedOmega>;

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