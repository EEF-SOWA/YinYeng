#pragma once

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
