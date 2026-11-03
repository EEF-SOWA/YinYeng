#include "DSP/AnalogEvenStage.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

void AnalogEvenStage::prepare(double sampleRate) noexcept {
#if YINYENG_ENABLE_WDF
    const auto safeSampleRate = std::isfinite(sampleRate) && sampleRate > 1.0
        ? static_cast<float>(sampleRate)
        : 48000.0f;
    coupling.prepare(safeSampleRate);
    plateLoad.prepare(safeSampleRate);
#else
    static_cast<void>(sampleRate);
#endif
    reset();
}

void AnalogEvenStage::reset() noexcept {
#if YINYENG_ENABLE_WDF
    coupling.reset();
    plateLoad.reset();
    source.setVoltage(0.0f);
    diode.incident(inverter.reflected());
    inverter.incident(diode.reflected());
    atRest = true;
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
    // floors at ~1e-9 residual even with a zero-voltage source, so a circuit
    // at rest short-circuits exact zero instead of leaking a constant
    // yang-scaled offset into the wet path (measured -2.8e-11 at the output).
    // After a signal the coupling capacitor still holds ~2.6e-3 of residual
    // (220k x 10 uF, ~2.2 s), so the circuit keeps running until that charge
    // is gone; cutting it earlier dropped the offset as an audible step.
    if (safeInput == 0.0f && atRest)
        return 0.0f;
    // A physical single diode is asymmetric, but YANG's public contract is
    // even-symmetric. A memory-free diode can be projected by evaluating both
    // signs and averaging them; a stateful WDF network cannot do that without
    // replaying or snapshotting its capacitor history. Feed the magnitude once
    // instead: the circuit state advances exactly once per sample and the
    // resulting transfer is still mathematically even for every history.
    const auto magnitude = std::abs(safeInput);
    source.setVoltage(magnitude);
    diode.incident(inverter.reflected());
    inverter.incident(diode.reflected());
    const auto evenResidual = chowdsp::wdft::voltage<float>(diode) - magnitude;
    atRest = safeInput == 0.0f && std::abs(evenResidual) < 1.0e-7f;
    if (atRest)
        return 0.0f;
    return std::isfinite(evenResidual)
        ? std::clamp(evenResidual, -1.0f, 1.0f)
        : 0.0f;
#else
    static_cast<void>(input);
    return 0.0f;
#endif
}

} // namespace yinyeng
