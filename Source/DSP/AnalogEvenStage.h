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

#if YINYENG_ENABLE_WDF
#include <chowdsp_wdf/chowdsp_wdf.h>
#endif

namespace yinyeng {

#if YINYENG_ENABLE_WDF
// chowdsp's omega4 with its regions branched instead of evaluated on both sides and selected: the same
// floats on a shorter dependency chain, which the diode sits on every sample. Below x1 omega3 is 0 and
// omega4 reduces exactly to exp(x).
struct BranchedOmega {
    static float omega(float x) noexcept {
        using namespace chowdsp::Omega;
        constexpr auto x1 = -3.341459552768620f;
        if (x < x1)
            return exp_approx<float>(x);
        constexpr auto a = -1.314293149877800e-3f;
        constexpr auto b = 4.775931364975583e-2f;
        constexpr auto c = 3.631952663804445e-1f;
        constexpr auto d = 6.313183464296682e-1f;
        const auto y = x < 8.0f ? estrin<3>({ a, b, c, d }, x) : x - log_approx<float>(x);
        return y - (y - exp_approx<float>(x - y)) / (y + 1.0f);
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
    float process(float input) noexcept;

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
