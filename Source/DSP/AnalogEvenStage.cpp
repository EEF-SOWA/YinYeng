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
    const auto safeFactor = std::isfinite(factor) && factor > 0.0f ? std::clamp(factor, 0.1f, 1.9f) : 1.0f;
    source.setResistanceValue(4700.0f * (2.0f - safeFactor));
    diode.setDiodeParameters(2.52e-9f * safeFactor, 25.85e-3f, 1.0f);
    reset();
#else
    static_cast<void>(factor);
#endif
}

} // namespace yinyeng
