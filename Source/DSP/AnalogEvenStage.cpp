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

float AnalogEvenStage::process(float input) noexcept {
#if YINYENG_ENABLE_WDF
    const auto safeInput = std::isfinite(input) ? std::clamp(input, -1.0f, 1.0f) : 0.0f;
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
