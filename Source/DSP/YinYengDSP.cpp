#include "DSP/YinYengDSP.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64) || (defined(_M_IX86) && _M_IX86_FP >= 1)
    #define YINYENG_DSP_HAS_SSE 1
    #include <xmmintrin.h>
#elif defined(__aarch64__) || defined(__arm64__)
    #define YINYENG_DSP_HAS_ARM_FPCR 1
#elif defined(_M_ARM64)
    #define YINYENG_DSP_HAS_MSVC_ARM64 1
    #include <arm64intr.h>
#endif

namespace yinyeng {

namespace {
// Scoped flush-to-zero guard for the standalone library path. Plugin hosts
// already set FTZ/DAZ via juce::ScopedNoDenormals, but this library is
// host-agnostic: its recursive filters (envelopes, bias followers, the flux
// integrator) decay exponentially and can linger in the denormal range for
// hundreds of milliseconds, where arithmetic runs orders of magnitude
// slower on affected CPUs. The caller's FP state is restored on exit, and
// flushing only touches values below ~1.2e-38 — inaudible by definition.
class ScopedFlushDenormals {
public:
    ScopedFlushDenormals() noexcept {
#if defined(YINYENG_DSP_HAS_SSE)
        previousMxcsr = _mm_getcsr();
        _mm_setcsr(previousMxcsr | 0x8040u); // FTZ (bit 15) + DAZ (bit 6)
#elif defined(YINYENG_DSP_HAS_ARM_FPCR)
        __asm__ volatile("mrs %0, fpcr" : "=r"(previousFpcr));
        __asm__ volatile("msr fpcr, %0" :: "r"(previousFpcr | (std::uint64_t{1} << 24)));
#elif defined(YINYENG_DSP_HAS_MSVC_ARM64)
        previousFpcr = _ReadStatusReg(ARM64_FPCR);
        _WriteStatusReg(ARM64_FPCR, previousFpcr | (std::uint64_t{1} << 24));
#endif
    }
    ~ScopedFlushDenormals() noexcept {
#if defined(YINYENG_DSP_HAS_SSE)
        _mm_setcsr(previousMxcsr);
#elif defined(YINYENG_DSP_HAS_ARM_FPCR)
        __asm__ volatile("msr fpcr, %0" :: "r"(previousFpcr));
#elif defined(YINYENG_DSP_HAS_MSVC_ARM64)
        _WriteStatusReg(ARM64_FPCR, previousFpcr);
#endif
    }
    ScopedFlushDenormals(const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator=(const ScopedFlushDenormals&) = delete;

private:
#if defined(YINYENG_DSP_HAS_SSE)
    unsigned int previousMxcsr = 0;
#elif defined(YINYENG_DSP_HAS_ARM_FPCR) || defined(YINYENG_DSP_HAS_MSVC_ARM64)
    std::uint64_t previousFpcr = 0;
#endif
};

float multiplyFinite(float value, float gain) noexcept {
    const auto maximum = std::numeric_limits<float>::max();
    if (value == 0.0f || gain == 0.0f)
        return 0.0f;

    if (std::abs(value) > maximum / std::abs(gain))
        return std::signbit(value) == std::signbit(gain) ? maximum : -maximum;

    return value * gain;
}

// Wet-branch colour ceiling. Auto Gain-off saturation previously peaked around
// 1.22 on hot tones, so the driven branch is bounded by a slope-matched tanh
// knee: perfectly transparent at or below 0.8, C1-continuous at the knee, and
// asymptotically limited to 0.88 with no lookahead, delay, or gain smoothing.
// It is applied after output trim but before Mix so a parallel blend does not
// make the dry and wet waveforms create a new limiter distortion product.
// 0.88 is measured, not cosmetic: the downsampler reconstructs about 10 % of
// overshoot on a flattened peak, so the previous 0.98 asymptote left the
// host-rate boundary ceiling clipping hot YANG and folding the 3rd harmonic
// of a 10 kHz tone back into the band (-40 dBc). At 0.88 the reconstruction
// stays under the boundary knee; YIN peaks below 0.861 and is untouched.
constexpr float kCeilingKneeTop = 0.8f;
constexpr float kCeilingRange = 0.08f; // (asymptote 0.88 - knee) sets slope 1 at the knee
constexpr float kSafetyKneeTop = 0.98f;
constexpr float kSafetyRange = 0.019f; // high-headroom final safety asymptote 0.999
// Plug-in boundary ceiling. The knee sits just under the commercial 0.98
// limit so in-range material passes untouched; the asymptote lands exactly on
// 0.98, so only genuine overshoot (downsampler reconstruction or a quality
// transition blend) is shaped. Reusing the 0.8 colour knee here would run the
// post-mix signal through the nonlinearity a second time.
constexpr float kBoundaryKneeTop = 0.961f;
constexpr float kBoundaryRange = 0.019f; // asymptote exactly 0.98

float ceilingWithKnee(float value, float knee, float range) noexcept {
    if (!(std::abs(value) > knee))
        return value;

    const auto sign = value < 0.0f ? -1.0f : 1.0f;
    const auto excess = std::abs(value) - knee;
    const auto compressed = knee + range * std::tanh(excess / range);
    const auto limited = sign * compressed;
    return std::isfinite(limited) ? limited : 0.0f;
}

float softCeiling(float value) noexcept {
    return ceilingWithKnee(value, kCeilingKneeTop, kCeilingRange);
}

float finalSafetyCeiling(float value) noexcept {
    return ceilingWithKnee(value, kSafetyKneeTop, kSafetyRange);
}

// Fixed low-frequency extraction and fast/slow envelopes used to keep the
// harmonic path from over-exciting the low end and to attenuate harmonic
// generation during transient attacks so drum/pluck impacts stay intact.
constexpr float kLowpassCutoffHz = 200.0f;
constexpr float kLowBandGain = 0.72f;
// Keep the full-band dry signal intact while gently reducing ultrasonic drive
// into the nonlinear branch. This lowers folded harmonics and high-frequency
// intermodulation without dulling the direct path. At higher host sample rates
// a fixed 12 kHz ceiling would unnecessarily remove audible air before the
// nonlinear stage, so the cutoff follows the host rate while retaining the
// proven 12 kHz floor and a 16 kHz ceiling. The fourth-order drive filter
// below gives 24 dB/oct of rejection, so this ceiling suppresses 18/19 kHz
// intermodulation while the flat passband keeps 10-15 kHz air intact.
constexpr float kHarmonicDriveLowpassMinimumHz = 12000.0f;
constexpr float kHarmonicDriveLowpassMaximumHz = 16000.0f;
constexpr float kHarmonicDriveLowpassReferenceRateHz = 48000.0f;
constexpr float kHarmonicDriveLowpassRateRatio = 0.125f;
constexpr float kAttackTimeMs = 3.0f;
constexpr float kReleaseTimeMs = 60.0f;
constexpr float kAttackAttenuation = 0.87f;
constexpr double kParameterSmoothingSeconds = 0.010;
// Wave 2-b transformer-flux low band. A real output transformer integrates
// the applied voltage (flux phi ~ integral of V dt) and its core saturates on
// that integral, so 40 Hz sees roughly three times the flux density of
// 120 Hz. A leaky integrator with the leak pole at 35 Hz reproduces the 1/f
// flux law plus winding loss, and tanh(x) - x supplies a 3rd-order-only
// (odd-symmetric) saturation curve, so the low end thickens the same way the
// odd YIN branch does instead of adding a second harmonic the YANG macro
// does not own. The integrator is already a unity-DC-gain leaky lowpass, so
// the injected depth must NOT carry its own 1/fs factor: doing so made the
// low band 6 dB quieter per oversampling doubling (Eco vs High differed by
// 12 dB at a 48 kHz host). The depth is a plain voicing constant and the
// engagement follows the YIN macro (silent when YIN = 0).
constexpr float kFluxCutoffHz = 35.0f;
// Voiced against the Normal (2^activeStages) internal rate the earlier
// 48000/sampleRate factor produced at 48 kHz, so the shipped Normal sound is
// unchanged while Eco/High now match it.
constexpr float kFluxDrive = 0.0625f;
constexpr float kFluxBlockTimeMs = 120.0f;
// Wave 4 analog finish (off by default). The damping cutoff glides
// geometrically from the open value toward the damped value as the program
// envelope rises - the way tape and transformer shelves soften highs under
// hot signal. The noise floor is a fixed-seed LCG per channel, gated by the
// same envelope: digital silence keeps the envelope at exactly zero, so the
// finish stays bit-silent even when enabled. Deterministic seed keeps every
// render reproducible.
constexpr float kFinishOpenCutoffHz = 18000.0f;
constexpr float kFinishDampedCutoffHz = 5000.0f;
constexpr float kFinishNoiseAmplitude = 1.5e-4f;
constexpr std::uint32_t kFinishNoiseSeedLeft = 0x1D872B41u;
constexpr std::uint32_t kFinishNoiseSeedRight = 0x2C19E5F3u;

float onePoleLowpassCoefficient(double sampleRate, float cutoffHz) noexcept {
    const auto omega = 2.0 * M_PI * static_cast<double>(cutoffHz) / sampleRate;
    return static_cast<float>(std::exp(-omega));
}

// Butterworth lowpass sections for the nonlinear drive pre-filter. One RBJ
// biquad gives a maximally flat passband and 12 dB/oct of ultrasonic
// rejection; the fourth-order filter below cascades two of them with the
// Butterworth pole Qs, so the same adaptive cutoff rejects 24 dB/oct. The
// extra slope removes near-Nyquist drive energy before the shapers, where it
// intermodulates, while the passband response stays flatter than the
// second-order one - so audible air is preserved instead of traded away.
struct DriveLowpassSection {
    float b0 = 0.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
};

DriveLowpassSection butterworthSection(double sampleRate, float cutoffHz, double q) noexcept {
    const auto omega = 2.0 * M_PI * static_cast<double>(cutoffHz) / sampleRate;
    const auto cosW = std::cos(omega);
    const auto sinW = std::sin(omega);
    const auto alpha = sinW / (2.0 * q);
    const auto a0 = 1.0 + alpha;
    return {
        static_cast<float>((1.0 - cosW) * 0.5 / a0),
        static_cast<float>((1.0 - cosW) / a0),
        static_cast<float>((1.0 - cosW) * 0.5 / a0),
        static_cast<float>(-2.0 * cosW / a0),
        static_cast<float>((1.0 - alpha) / a0)
    };
}

struct DriveLowpassCoefficients {
    DriveLowpassSection first;
    DriveLowpassSection second;
};

DriveLowpassCoefficients butterworthLowpass(double sampleRate, float cutoffHz) noexcept {
    // Fourth-order Butterworth pole Qs: 1 / (2 cos(pi/8)) and 1 / (2 cos(3pi/8)).
    constexpr double kQ1 = 0.54119610014619698;
    constexpr double kQ2 = 1.30656296487637653;
    return { butterworthSection(sampleRate, cutoffHz, kQ1),
             butterworthSection(sampleRate, cutoffHz, kQ2) };
}

float envelopeCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return static_cast<float>(std::exp(-1.0 / (sampleRate * timeSeconds)));
}

float harmonicDriveCutoff(double processingSampleRate, double hostSampleRate) noexcept {
    // Do not widen the generated-harmonic band merely because a 48 kHz host
    // selected an internal 2x/4x quality path. That would spend the extra
    // bandwidth on alias-prone content and reverse the quality ordering.
    if (hostSampleRate <= static_cast<double>(kHarmonicDriveLowpassReferenceRateHz)
        || processingSampleRate > hostSampleRate + 1.0)
        return kHarmonicDriveLowpassMinimumHz;

    const auto rateDelta = std::max(0.0f,
                                    static_cast<float>(hostSampleRate)
                                        - kHarmonicDriveLowpassReferenceRateHz);
    const auto rateScaled = kHarmonicDriveLowpassMinimumHz
                          + rateDelta * kHarmonicDriveLowpassRateRatio;
    return std::clamp(rateScaled, kHarmonicDriveLowpassMinimumHz,
                      kHarmonicDriveLowpassMaximumHz);
}

}

Processor::Processor() {
    prepare(48000.0, 0);
}

void Processor::LinearSmoother::setCurrentAndTarget(float value) noexcept {
    current = value;
    target = value;
    step = 0.0f;
    remaining = 0;
}

void Processor::LinearSmoother::setTarget(float value, std::size_t rampSamples) noexcept {
    if (value == target)
        return;

    target = value;
    remaining = std::max<std::size_t>(rampSamples, 1);
    step = (target - current) / static_cast<float>(remaining);
}

float Processor::LinearSmoother::next() noexcept {
    if (remaining > 0) {
        current += step;
        --remaining;
        if (remaining == 0)
            current = target;
    }
    return current;
}

void Processor::prepare(double newSampleRate, std::size_t, double newHostSampleRate) {
    sampleRate = newSampleRate > 0.0 && std::isfinite(newSampleRate) ? newSampleRate : 48000.0;
    const auto hostSampleRate = newHostSampleRate > 0.0 && std::isfinite(newHostSampleRate)
        ? newHostSampleRate
        : sampleRate;
    lowpassCoefficient = onePoleLowpassCoefficient(sampleRate, kLowpassCutoffHz);
    const auto driveCutoff = harmonicDriveCutoff(sampleRate, hostSampleRate);
    const auto driveLp = butterworthLowpass(sampleRate, driveCutoff);
    driveLp1B0 = driveLp.first.b0;
    driveLp1B1 = driveLp.first.b1;
    driveLp1B2 = driveLp.first.b2;
    driveLp1A1 = driveLp.first.a1;
    driveLp1A2 = driveLp.first.a2;
    driveLp2B0 = driveLp.second.b0;
    driveLp2B1 = driveLp.second.b1;
    driveLp2B2 = driveLp.second.b2;
    driveLp2A1 = driveLp.second.a1;
    driveLp2A2 = driveLp.second.a2;
    // The output-stage bandwidth limit sits half an octave above the drive
    // cutoff: residual hash is trimmed without dulling the audible band.
    plateLowpassCoefficient = onePoleLowpassCoefficient(sampleRate, driveCutoff * 1.5f);
    envelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs);
    envelopeReleaseCoefficient = envelopeCoefficient(sampleRate, kReleaseTimeMs);
    slowEnvelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs * 8.0f);
    sagCoefficient = onePoleLowpassCoefficient(sampleRate, 120.0f);
    fluxLeakCoefficient = onePoleLowpassCoefficient(sampleRate, kFluxCutoffHz);
    fluxBlockCoefficient = onePoleLowpassCoefficient(sampleRate, kFluxBlockTimeMs);
    finishOpenCoefficient = onePoleLowpassCoefficient(sampleRate, kFinishOpenCutoffHz);
    const auto dampedCoefficient = onePoleLowpassCoefficient(sampleRate, kFinishDampedCutoffHz);
    finishCutoffLogRatio = std::log(dampedCoefficient / finishOpenCoefficient);
    smoothingSamples = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(sampleRate * kParameterSmoothingSeconds)));
    for (auto& engine : harmonicEngines)
        engine.prepare(sampleRate);
    levelMatcher.prepare(sampleRate);
    reset();
}

void Processor::reset() {
    for (auto& engine : harmonicEngines)
        engine.reset();
    for (auto& state : shapingStates)
        state = ShapingState{};
    levelMatcher.reset();
    sagEnvelope = 0.0f;
    linkedDriveMagnitude = 0.0f;
    for (std::size_t finishChannel = 0; finishChannel < shapingStates.size(); ++finishChannel)
        shapingStates[finishChannel].noiseState = finishChannel == 0
            ? kFinishNoiseSeedLeft
            : kFinishNoiseSeedRight;
    smoothersInitialized = false;
}

void Processor::setParameters(const Parameters& newParameters) {
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };

    parameters = newParameters;
    parameters.yin = std::clamp(finiteOr(parameters.yin, 0.0f), 0.0f, 1.0f);
    parameters.yang = std::clamp(finiteOr(parameters.yang, 0.0f), 0.0f, 1.0f);
    parameters.inputDb = std::clamp(finiteOr(parameters.inputDb, 0.0f), -24.0f, 24.0f);
    parameters.mix = std::clamp(finiteOr(parameters.mix, 1.0f), 0.0f, 1.0f);
    parameters.outputDb = std::clamp(finiteOr(parameters.outputDb, 0.0f), -24.0f, 24.0f);

    for (auto& engine : harmonicEngines)
        engine.setAntialiasing(parameters.antialias);

    if (!smoothersInitialized) {
        initializeSmoothers();
    } else {
        analogFinish = parameters.analogFinish;
        yinSmoother.setTarget(parameters.yin, smoothingSamples);
        yangSmoother.setTarget(parameters.yang, smoothingSamples);
        if (parameters.inputDb != cachedInputDb) {
            cachedInputDb = parameters.inputDb;
            inputGainTarget = dbToGain(cachedInputDb);
        }
        inputGainSmoother.setTarget(inputGainTarget, smoothingSamples);
        mixSmoother.setTarget(parameters.mix, smoothingSamples);
        if (parameters.outputDb != cachedOutputDb) {
            cachedOutputDb = parameters.outputDb;
            outputGainTarget = dbToGain(cachedOutputDb);
        }
        outputGainSmoother.setTarget(outputGainTarget, smoothingSamples);
    }
}

float Processor::dbToGain(float db) noexcept {
    return std::pow(10.0f, db / 20.0f);
}

void Processor::initializeSmoothers() noexcept {
    yinSmoother.setCurrentAndTarget(parameters.yin);
    yangSmoother.setCurrentAndTarget(parameters.yang);
    cachedInputDb = parameters.inputDb;
    inputGainTarget = dbToGain(cachedInputDb);
    inputGainSmoother.setCurrentAndTarget(inputGainTarget);
    mixSmoother.setCurrentAndTarget(parameters.mix);
    cachedOutputDb = parameters.outputDb;
    outputGainTarget = dbToGain(cachedOutputDb);
    outputGainSmoother.setCurrentAndTarget(outputGainTarget);
    smoothersInitialized = true;
    analogFinish = parameters.analogFinish;
}

Processor::SmoothedParameters Processor::nextSmoothedParameters() noexcept {
    if (!smoothersInitialized)
        initializeSmoothers();

    return SmoothedParameters {
        yinSmoother.next(),
        yangSmoother.next(),
        inputGainSmoother.next(),
        mixSmoother.next(),
        outputGainSmoother.next()
    };
}

Processor::ShapedSample Processor::shapeChannel(float input,
                                                 int channel,
                                                 const SmoothedParameters& smoothed,
                                                 float sagGain) noexcept {
    // Treat invalid host samples as digital silence so they cannot enter any
    // recursive filter, envelope, or auto-gain state.
    const auto safeInput = std::isfinite(input) ? input : 0.0f;
    // Input is a drive trim, not a second output fader. Keep the dry branch
    // at the host level so Mix < 1 can blend colour without feeding the dry
    // signal through the output ceiling merely because the drive is high.
    // The driven copy below still receives the full input trim.
    const auto dry = safeInput;
    const auto driven = multiplyFinite(safeInput, smoothed.inputGain);
    float wet = dry;
    // When the harmonic path is disengaged the engine has no drive signal, so
    // the program tracker keeps running on the driven magnitude instead of
    // dropping to zero; the linked value stays continuous through a macro ramp.
    float driveMagnitude = std::isfinite(driven) ? std::abs(driven) : 0.0f;
    if (std::isfinite(driven) && !(smoothed.yin == 0.0f && smoothed.yang == 0.0f)) {
        auto& shaping = shapingStates[static_cast<std::size_t>(channel)];

        shaping.lowpass = lowpassCoefficient * shaping.lowpass + (1.0f - lowpassCoefficient) * driven;
        if (!std::isfinite(shaping.lowpass))
            shaping.lowpass = 0.0f;
        const auto presenceInput = driven - shaping.lowpass * kLowBandGain;

        const auto rectified = std::abs(driven);
        shaping.fastEnvelope = rectified > shaping.fastEnvelope
            ? envelopeAttackCoefficient * shaping.fastEnvelope + (1.0f - envelopeAttackCoefficient) * rectified
            : envelopeReleaseCoefficient * shaping.fastEnvelope + (1.0f - envelopeReleaseCoefficient) * rectified;
        shaping.slowEnvelope = rectified > shaping.slowEnvelope
            ? slowEnvelopeAttackCoefficient * shaping.slowEnvelope + (1.0f - slowEnvelopeAttackCoefficient) * rectified
            : envelopeReleaseCoefficient * shaping.slowEnvelope + (1.0f - envelopeReleaseCoefficient) * rectified;
        if (!std::isfinite(shaping.fastEnvelope))
            shaping.fastEnvelope = 0.0f;
        if (!std::isfinite(shaping.slowEnvelope))
            shaping.slowEnvelope = 0.0f;
        const auto attack = std::isfinite(presenceInput)
            ? std::max(0.0f, shaping.fastEnvelope - shaping.slowEnvelope)
            : 0.0f;
        const auto normalizedAttack = std::clamp(
            attack / std::max(shaping.fastEnvelope, 1.0e-4f), 0.0f, 1.0f);

        const auto safePresenceInput = std::isfinite(presenceInput) ? presenceInput : driven;
        // Fourth-order Butterworth as two cascaded transposed direct-form II
        // biquads: 24 dB/oct of ultrasonic rejection keeps near-Nyquist drive
        // energy out of the shapers while the flat passband preserves air.
        // The dry path is never filtered.
        const auto driveStage1 = driveLp1B0 * safePresenceInput + shaping.driveLpZ1;
        shaping.driveLpZ1 = driveLp1B1 * safePresenceInput
                          - driveLp1A1 * driveStage1 + shaping.driveLpZ2;
        shaping.driveLpZ2 = driveLp1B2 * safePresenceInput - driveLp1A2 * driveStage1;
        const auto driveStage2 = driveLp2B0 * driveStage1 + shaping.driveLpZ3;
        shaping.driveLpZ3 = driveLp2B1 * driveStage1
                          - driveLp2A1 * driveStage2 + shaping.driveLpZ4;
        shaping.driveLpZ4 = driveLp2B2 * driveStage1 - driveLp2A2 * driveStage2;
        if (!std::isfinite(shaping.driveLpZ1) || !std::isfinite(shaping.driveLpZ2)
            || !std::isfinite(shaping.driveLpZ3) || !std::isfinite(shaping.driveLpZ4)) {
            shaping.driveLpZ1 = 0.0f;
            shaping.driveLpZ2 = 0.0f;
            shaping.driveLpZ3 = 0.0f;
            shaping.driveLpZ4 = 0.0f;
        }
        const auto driveFiltered = driveStage2;
        const auto safeFiltered = std::isfinite(driveFiltered) ? driveFiltered : safePresenceInput;
        const auto shapedInput = safeFiltered
                               * (1.0f - kAttackAttenuation * normalizedAttack);
        // Report the magnitude this engine actually sees, so the stereo-linked
        // value the processor shares back is the same quantity the engine
        // would have derived from its own input.
        // Guarded because the value is shared with the other channel: one
        // non-finite sample here must not poison both engines.
        driveMagnitude = std::isfinite(shapedInput) ? std::abs(shapedInput) : 0.0f;
        const auto shapedWet = harmonicEngines[static_cast<std::size_t>(channel)].process(shapedInput);
        auto residual = shapedWet - shapedInput;

        // Wave 2-b transformer-flux low band. The low band of the driven signal
        // drives a leaky flux integrator; its saturated remainder is mixed
        // back into the wet path only. The saturated waveform is DC-blocked
        // first so no integration drift can reach the output, and digital
        // silence keeps both flux states at exactly zero.
        const auto fluxDry = fluxLeakCoefficient * shaping.flux
                           + (1.0f - fluxLeakCoefficient) * shaping.lowpass;
        shaping.flux = fluxDry;
        if (!std::isfinite(shaping.flux))
            shaping.flux = 0.0f;
        const auto fluxSaturated = kFluxDrive * smoothed.yin
                                 * (std::tanh(fluxDry) - fluxDry);
        shaping.fluxDcBlock = fluxBlockCoefficient * shaping.fluxDcBlock
                            + (1.0f - fluxBlockCoefficient) * fluxSaturated;
        const auto fluxResidual = fluxSaturated - shaping.fluxDcBlock;
        if (!std::isfinite(shaping.fluxDcBlock))
            shaping.fluxDcBlock = 0.0f;
        if (fluxStageEnabled)
            residual += fluxResidual;

        // Wave 4 analog finish (Parameters::analogFinish; default off skips
        // both stages entirely, preserving bit-identical legacy
        // behaviour). Dynamic HF damping uses the shaping envelope, which is
        // exactly zero on digital silence, so the gated noise also lands at
        // exactly zero there and the silence contract survives.
        if (analogFinish) {
            // Geometric glide of the one-pole coefficient between the open
            // and damped cutoffs as the program envelope rises.
            const auto cutoffMix = std::min(shaping.slowEnvelope * 2.5f, 1.0f);
            const auto dampingCoefficient = finishOpenCoefficient
                * std::exp(finishCutoffLogRatio * cutoffMix);
            shaping.finishLowpass = dampingCoefficient * shaping.finishLowpass
                                  + (1.0f - dampingCoefficient) * residual;
            auto damped = shaping.finishLowpass;
            if (!std::isfinite(damped))
                damped = 0.0f;
            // Fixed-seed LCG noise, gated by the same envelope: exactly zero
            // on digital silence, deterministic across renders and hosts.
            const auto noiseGate = std::min(shaping.slowEnvelope * 4.0f, 1.0f);
            auto& rng = shaping.noiseState;
            rng = rng * 1664525u + 1013904223u;
            damped += (static_cast<float>(rng >> 8) / 8388608.0f - 1.0f)
                    * kFinishNoiseAmplitude * noiseGate;
            residual = damped;
        }

        // Output-stage bandwidth limit. Real plate/transformer chains stop
        // producing energy far above the audible band, so the generated
        // residual is rolled off at half an octave over the drive cutoff;
        // remaining folded hash lands in the same stopband. The dry signal
        // is untouched and digital silence keeps the state at exactly zero.
        shaping.plateLowpass = plateLowpassCoefficient * shaping.plateLowpass
                             + (1.0f - plateLowpassCoefficient) * residual;
        if (!std::isfinite(shaping.plateLowpass))
            shaping.plateLowpass = 0.0f;
        residual = shaping.plateLowpass;

        // Power-supply sag attenuates the generated harmonic residual only;
        // the dry path stays bit-transparent at any level.
        const auto saggedResidual = sagGain * residual;
        wet = std::isfinite(saggedResidual) ? dry + saggedResidual : dry;
    }
    return ShapedSample{ dry, wet, driveMagnitude };
}

void Processor::setStereoComponentTolerance(float factor) noexcept {
    harmonicEngines[1].setComponentTolerance(factor);
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr || parameters.bypass)
        return;

    const ScopedFlushDenormals flushDenormals;

    const auto mono = left == right;
    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto smoothed = nextSmoothedParameters();
        for (auto& engine : harmonicEngines)
            engine.setMacros(smoothed.yin, smoothed.yang);

        // Stereo-linked power-supply sag envelope. A slow one-pole of the
        // input magnitude gently attenuates the generated harmonic residual
        // at hot sustained levels, reproducing valve-rectifier compression.
        const auto safeLeft = std::isfinite(left[index]) ? std::abs(left[index]) : 0.0f;
        const auto safeRight = mono ? safeLeft
            : (std::isfinite(right[index]) ? std::abs(right[index]) : 0.0f);
        sagEnvelope = sagCoefficient * sagEnvelope
                    + (1.0f - sagCoefficient) * std::max(safeLeft, safeRight);
        const auto sagGain = 1.0f - 0.15f * std::min(sagEnvelope, 1.0f);

        // Stereo program linkage: both engines receive the same program
        // magnitude so a level difference between the channels cannot split the
        // harmonic density between them. The value is the previous sample's
        // maximum because the drive signal only exists after the shaping
        // filters have run; one sample of delay is negligible against the
        // 2-80 ms program envelopes it feeds.
        for (auto& engine : harmonicEngines)
            engine.setLinkedEnvelopeMagnitude(linkedDriveMagnitude);

        // Shared thermal-drift evaluation: in stereo both engines count from
        // the same reset point, so one sin pair per sample feeds both. An
        // engine whose counter diverged gets a key that cannot match and
        // evaluates its own drift, preserving per-counter behaviour. Mono
        // runs only engine 0, so the idle engine is not supplied (its stale
        // index would otherwise evict the cache every sample).
        for (std::size_t channel = 0; channel < (mono ? 1u : 2u); ++channel) {
            auto& engine = harmonicEngines[channel];
            const auto index = engine.nextDriftIndex();
            if (index != driftCacheIndex) {
                driftCacheValue = HarmonicEngine::evaluateDrift(index, sampleRate);
                driftCacheIndex = index;
            }
            engine.supplyDrift(index, driftCacheValue);
        }

        const auto leftShaped = shapeChannel(left[index], 0, smoothed, sagGain);
        const auto rightShaped = mono ? leftShaped : shapeChannel(right[index], 1, smoothed, sagGain);
        linkedDriveMagnitude = mono
            ? leftShaped.driveMagnitude
            : std::max(leftShaped.driveMagnitude, rightShaped.driveMagnitude);

        // Link channels by power, not by their summed waveform. Summing first
        // makes the estimate depend on stereo phase and collapses for an
        // antiphase signal even though its acoustic energy is unchanged.
        const auto square = [](float value) noexcept {
            const auto sample = static_cast<double>(value);
            return sample * sample;
        };
        const auto linkedDryPower = mono
            ? square(leftShaped.dry)
            : 0.5 * (square(leftShaped.dry) + square(rightShaped.dry));
        const auto linkedWetPower = mono
            ? square(leftShaped.wet)
            : 0.5 * (square(leftShaped.wet) + square(rightShaped.wet));
        levelMatcher.observeEnergy(linkedDryPower, linkedWetPower);
        const auto compensation = levelMatcher.processGain(parameters.autoGain);

        const auto finishChannel = [smoothed, compensation](const ShapedSample& shaped) noexcept {
            const auto outputDry = multiplyFinite(shaped.dry, smoothed.outputGain);
            const auto outputWet = multiplyFinite(multiplyFinite(shaped.wet, compensation),
                                                  smoothed.outputGain);
            // The generated residual alone is what must stay inside the
            // reconstruction-safe 0.88 envelope; the dry signal is programme,
            // not colour. Ceiling the whole wet branch (dry + residual) as
            // before meant a 0 dBFS dry passed through at 0.873 (-1.18 dBFS)
            // even with both macros at zero, which is an unacceptable loss of
            // the dry path at 32-bit float mix headroom. Limiting the residual
            // keeps the dry bit-transparent and still bounds the overshoot the
            // downsampler reconstructs.
            const auto compensatedResidual = outputWet - outputDry;
            const auto limitedWet = outputDry + softCeiling(compensatedResidual);
            const auto mixed = outputDry * (1.0f - smoothed.mix) + limitedWet * smoothed.mix;
            // Only an actually overloaded blend reaches this high-headroom
            // guard. At Mix=1 it is transparent after the residual ceiling;
            // at Mix<1 it avoids making dry+wet interaction the main colour.
            return finalSafetyCeiling(mixed);
        };

        left[index] = finishChannel(leftShaped);
        if (!mono)
            right[index] = finishChannel(rightShaped);
    }
}

float applyOutputCeiling(float value) noexcept {
    return ceilingWithKnee(value, kBoundaryKneeTop, kBoundaryRange);
}

} // namespace yinyeng
