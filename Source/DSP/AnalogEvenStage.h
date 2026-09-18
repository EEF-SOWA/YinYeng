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

// A bounded, memory-free single-diode circuit used as one colour component of
// the YANG residual. The class has no runtime allocation and exposes the same
// lifecycle as stateful models so it can be replaced by a richer WDF later.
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
    using Inverter = chowdsp::wdft::PolarityInverterT<float, VoltageSource>;
    using Diode = chowdsp::wdft::DiodeT<float, Inverter>;

    VoltageSource source { 4700.0f };
    Inverter inverter { source };
    Diode diode { inverter, 2.52e-9f, 25.85e-3f, 1.0f };
#endif
};

} // namespace yinyeng
