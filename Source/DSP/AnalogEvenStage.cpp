#include "DSP/AnalogEvenStage.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

void AnalogEvenStage::prepare(double) noexcept {
    reset();
}

void AnalogEvenStage::reset() noexcept {
#if YINYENG_ENABLE_WDF
    source.setVoltage(0.0f);
    diode.incident(inverter.reflected());
    inverter.incident(diode.reflected());
#endif
}

void AnalogEvenStage::setComponentTolerance(float factor) noexcept {
#if YINYENG_ENABLE_WDF
    // Component-tolerance detune: real diodes vary tens of percent in
    // saturation current between samples, and the drive pot contributes a
    // little series resistance. Offsetting both moves the conduction knee
    // without touching the even-symmetric contract. Channel 0 keeps
    // factor == 1.0 so mono renders stay bit-identical.
    const auto safeFactor = std::isfinite(factor) && factor > 0.0f ? factor : 1.0f;
    source.setResistanceValue(4700.0f * (2.0f - safeFactor));
    diode.setDiodeParameters(2.52e-9f * safeFactor, 25.85e-3f, 1.0f);
    reset();
#else
    static_cast<void>(factor);
#endif
}

float AnalogEvenStage::process(float input) noexcept {
#if YINYENG_ENABLE_WDF
    const auto safeInput = std::isfinite(input) ? std::clamp(input, -1.0f, 1.0f) : 0.0f;
    // Digital silence must stay bit-silent. The WDF diode's Newton solver
    // floors at ~1e-9 residual even with a zero-voltage source, so the exact
    // zero case short-circuits the circuit instead of leaking a constant
    // yang-scaled offset into the wet path (measured -2.8e-11 at the output).
    if (safeInput == 0.0f)
        return 0.0f;
    const auto evaluateResidual = [this](float value) noexcept {
        source.setVoltage(value);
        diode.incident(inverter.reflected());
        inverter.incident(diode.reflected());
        return chowdsp::wdft::voltage<float>(diode) - value;
    };

    // A physical single diode is asymmetric but its transfer also contains an
    // odd component. Project the circuit residual onto its even-symmetric part
    // so the analogue colour cannot violate the public YANG=even contract.
    const auto positive = evaluateResidual(safeInput);
    const auto negative = evaluateResidual(-safeInput);
    const auto evenResidual = 0.5f * (positive + negative);
    return std::isfinite(evenResidual)
        ? std::clamp(evenResidual, -1.0f, 1.0f)
        : 0.0f;
#else
    static_cast<void>(input);
    return 0.0f;
#endif
}

} // namespace yinyeng
