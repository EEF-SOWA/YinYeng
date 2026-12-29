#include "DSP/YinYengDSP.h"
#include "DSP/FastMath.h"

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

// Left out of line, the per-sample shapeChannel and finishChannel calls spilled and reloaded their state every sample.
#if defined(_MSC_VER)
    #define YINYENG_DSP_FORCE_INLINE
#else
    #define YINYENG_DSP_FORCE_INLINE __attribute__((always_inline))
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

// Host samples are sanitized once at the processor boundary; clamping to a
// musically unreachable ceiling keeps every downstream state finite without a
// per-operation isfinite branch on the audio path.
constexpr float kMaxInputMagnitude = 256.0f;
float sanitizedInput(float input) noexcept {
    return std::abs(input) <= kMaxInputMagnitude
        ? input
        : (std::isfinite(input) ? std::copysign(kMaxInputMagnitude, input) : 0.0f);
}

// Wet-branch colour ceiling. Auto Gain-off saturation previously peaked around
// 1.22 on hot tones, so the driven branch is bounded by a slope-matched tanh
// knee: perfectly transparent at or below 0.8, C1-continuous at the knee, and
// asymptotically limited to 0.98 with no lookahead, delay, or gain smoothing.
// It is applied after output trim but before Mix so a parallel blend does not
// make the dry and wet waveforms create a new limiter distortion product.
constexpr float kCeilingKneeTop = 0.8f;
constexpr float kCeilingRange = 0.18f; // (asymptote 0.98 - knee) sets slope 1 at the knee
// Full colour from macro 0.25, below every factory preset (0.28) and the reference grid, so only the disengaged range changes.
constexpr float kCeilingMacroSlope = 4.0f;
constexpr float kSafetyKneeTop = 0.98f;
constexpr float kSafetyRange = 0.019f; // high-headroom final safety asymptote 0.999
// Plug-in boundary ceiling. The knee sits just under the commercial 0.98
// limit so in-range material passes untouched; the asymptote lands exactly on
// 0.98. It shapes overshoot (downsampler reconstruction or a quality transition
// blend) and, with the colour ceiling faded out below macro 0.25, hot program
// too. It runs at the host rate, so sustained hot tones alias there: accepted so
// the default instance stays free of the 0.8-knee colour. Reusing that knee here
// would run the post-mix signal through the nonlinearity a second time.
constexpr float kBoundaryKneeTop = 0.961f;
constexpr float kBoundaryRange = 0.019f; // asymptote exactly 0.98

float ceilingWithKnee(float value, float knee, float range) noexcept {
    if (!(std::abs(value) > knee))
        return value;

    const auto sign = value < 0.0f ? -1.0f : 1.0f;
    const auto excess = std::abs(value) - knee;
    const auto compressed = knee + range * fastTanh(excess / range);
    return sign * compressed;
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
// Bass weight comes as gain on the generated residual below this corner, not as drive: a lower YIN low cut
// pushed the hot end of the macro into the H3 null (375 Hz, amp 0.8: H3 -22 dB at 100% fell to -43 dB at 90%),
// and more YANG low-band drive tipped seven lean-YIN presets to the even family.
// At 1.5 and above the YIN-vs-YANG separation test fails.
constexpr float kLowResidualHz = 250.0f;
constexpr float kLowResidualBoost = 1.2f;
// The boost leaves out what sits below this corner: a faded note's leftover mean and the coupling capacitor's
// seconds-long decay live there, and boosting them made that thump 7 dB louder and the tail 1.8 s longer.
constexpr float kSubResidualHz = 30.0f;
// The boost follows the bass share of the input. Low residual made by higher notes is their difference tone
// (1000+1100 Hz gives 100 Hz), and boosting that too muddied chords by 6 dB. Full boost from a 0.5 share
// (a note under ~350 Hz), none under 0.2 (content over ~1 kHz). 200 Hz sits clear of the slope on purpose:
// on it a freshly primed quality path read a different share and the switch changed the level.
constexpr float kBassShareFull = 0.5f;
constexpr float kBassShareNone = 0.2f;
// Keep the full-band dry signal intact while gently reducing ultrasonic drive
// into the nonlinear branch. This lowers folded harmonics and high-frequency
// intermodulation without dulling the direct path. The cutoff is fixed so every
// host rate keeps one voicing. 12 kHz left the 14 kHz alias probe 12 dB higher, which capped the residual gain.
constexpr float kHarmonicDriveLowpassHz = 9000.0f;
constexpr float kPlateLowpassHz = 18000.0f;
constexpr float kAttackTimeMs = 3.0f;
constexpr float kReleaseTimeMs = 60.0f;
constexpr float kAttackAttenuation = 0.87f;
constexpr double kParameterSmoothingSeconds = 0.010;
// 역린 (Punish): 12 dB more drive into the shapers, taken back off the generated residual so the
// fundamental does not swell past Auto Gain's -12 dB floor. 18-20 dB left max macros on a -6 dBFS
// tone 5 dB louder after Auto Gain; 12 dB keeps every measured case within about 1 dB.
constexpr float kPunishDb = 12.0f;
const float kPunishGain = std::pow(10.0f, kPunishDb / 20.0f);
// Digital silence plays back what the engine still holds of the note (its mean and the circuit's coupling
// capacitor) as a thump of up to tens of ms. Fading the generated part out hides it in the click of the cut.
constexpr double kSilenceHoldSeconds = 0.0005;
constexpr float kSilenceFadeMs = 1.0f;
constexpr double kSilenceRiseSeconds = 0.001;
// Intentionally fast for a sag envelope: the time constant is about 1.3 ms.
constexpr float kSagFollowerCutoffHz = 120.0f;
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
// Tape output stage. Output gain above 0 dB fades in a Jiles-Atherton tape (JilesAthertonTape) by
// +6 dB: hysteresis compression and level-dependent HF loss; at 0 dB and below it is bit-exact bypass.
constexpr float kTapeFullGain = 2.0f;
constexpr float kTapeDampedCutoffHz = 7000.0f;
constexpr float kTapeDampingKnee = 0.25f;
constexpr float kTapeDampingSpan = 0.75f;
constexpr float kTapeDampingDepth = 0.6f; // JA already dulls highs; full depth on top overshoots the old tape
constexpr float kTapeAttackMs = 5.0f;
constexpr float kTapeReleaseMs = 150.0f;
constexpr float kFinishOpenCutoffHz = 18000.0f;
constexpr float kFinishDampedCutoffHz = 5000.0f;
constexpr float kFinishNoiseAmplitude = 1.5e-4f; // voiced at Normal's 192 kHz internal rate
constexpr double kFinishNoiseReferenceRateHz = 192000.0;
constexpr std::uint32_t kFinishNoiseSeedLeft = 0x1D872B41u;
constexpr std::uint32_t kFinishNoiseSeedRight = 0x2C19E5F3u;

// K*tanh(x/K) with first-order antiderivative antialiasing: plain tanh at +12 dB output folded

float onePoleLowpassCoefficient(double sampleRate, float cutoffHz) noexcept {
    const auto omega = 2.0 * M_PI * static_cast<double>(cutoffHz) / sampleRate;
    return static_cast<float>(std::exp(-omega));
}

// Second-order Butterworth lowpass (RBJ biquad, Q = 1/sqrt(2)) for the
// nonlinear drive pre-filter. Maximally flat passband, 12 dB/oct of
// ultrasonic rejection - twice the slope of the one-pole it replaces - so
// less near-Nyquist energy folds through the shapers at a given cutoff.
struct DriveLowpassCoefficients {
    float b0 = 0.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
};

DriveLowpassCoefficients butterworthLowpass(double sampleRate, float cutoffHz) noexcept {
    const auto omega = 2.0 * M_PI * static_cast<double>(cutoffHz) / sampleRate;
    const auto cosW = std::cos(omega);
    const auto sinW = std::sin(omega);
    const auto alpha = sinW / (2.0 * 0.70710678118654752);
    const auto a0 = 1.0 + alpha;
    return {
        static_cast<float>((1.0 - cosW) * 0.5 / a0),
        static_cast<float>((1.0 - cosW) / a0),
        static_cast<float>((1.0 - cosW) * 0.5 / a0),
        static_cast<float>(-2.0 * cosW / a0),
        static_cast<float>((1.0 - alpha) / a0)
    };
}

float envelopeCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return static_cast<float>(std::exp(-1.0 / (sampleRate * timeSeconds)));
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

void Processor::prepare(double newSampleRate, std::size_t) {
    sampleRate = newSampleRate > 0.0 && std::isfinite(newSampleRate) ? newSampleRate : 48000.0;
    lowpassCoefficient = onePoleLowpassCoefficient(sampleRate, kLowpassCutoffHz);
    lowpassOneMinus = 1.0f - lowpassCoefficient;
    const auto driveLp = butterworthLowpass(sampleRate, kHarmonicDriveLowpassHz);
    driveLpB0 = driveLp.b0;
    driveLpB1 = driveLp.b1;
    driveLpB2 = driveLp.b2;
    driveLpA1 = driveLp.a1;
    driveLpA2 = driveLp.a2;
    // The output-stage bandwidth limit trims residual hash without dulling the audible band.
    plateLowpassCoefficient = onePoleLowpassCoefficient(sampleRate, kPlateLowpassHz);
    plateLowpassOneMinus = 1.0f - plateLowpassCoefficient;
    lowResidualCoefficient = onePoleLowpassCoefficient(sampleRate, kLowResidualHz);
    lowResidualOneMinus = 1.0f - lowResidualCoefficient;
    subResidualCoefficient = onePoleLowpassCoefficient(sampleRate, kSubResidualHz);
    subResidualOneMinus = 1.0f - subResidualCoefficient;
    envelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs);
    envelopeAttackOneMinus = 1.0f - envelopeAttackCoefficient;
    envelopeReleaseCoefficient = envelopeCoefficient(sampleRate, kReleaseTimeMs);
    envelopeReleaseOneMinus = 1.0f - envelopeReleaseCoefficient;
    slowEnvelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs * 8.0f);
    slowEnvelopeAttackOneMinus = 1.0f - slowEnvelopeAttackCoefficient;
    sagCoefficient = onePoleLowpassCoefficient(sampleRate, kSagFollowerCutoffHz);
    sagOneMinus = 1.0f - sagCoefficient;
    fluxLeakCoefficient = onePoleLowpassCoefficient(sampleRate, kFluxCutoffHz);
    fluxLeakOneMinus = 1.0f - fluxLeakCoefficient;
    fluxBlockCoefficient = envelopeCoefficient(sampleRate, kFluxBlockTimeMs);
    fluxBlockOneMinus = 1.0f - fluxBlockCoefficient;
    finishOpenCoefficient = onePoleLowpassCoefficient(sampleRate, kFinishOpenCutoffHz);
    const auto dampedCoefficient = onePoleLowpassCoefficient(sampleRate, kFinishDampedCutoffHz);
    finishCutoffLogRatio = std::log(dampedCoefficient / finishOpenCoefficient);
    // White noise spreads over the whole internal band, so an equal in-band floor needs amplitude ~ sqrt(rate).
    finishNoiseAmplitude = kFinishNoiseAmplitude * static_cast<float>(std::sqrt(sampleRate / kFinishNoiseReferenceRateHz));
    silenceHoldSamples = static_cast<std::uint32_t>(std::llround(sampleRate * kSilenceHoldSeconds));
    silenceFadeCoefficient = envelopeCoefficient(sampleRate, kSilenceFadeMs);
    silenceRiseStep = static_cast<float>(1.0 / (sampleRate * kSilenceRiseSeconds));
    smoothingSamples = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(sampleRate * kParameterSmoothingSeconds)));
    for (auto& engine : harmonicEngines)
        engine.prepare(sampleRate);
    levelMatcher.prepare(sampleRate);
    yangCompressor.prepare(sampleRate);
    for (auto& channelStages : tapeStages)
        for (auto& stage : channelStages)
            stage.prepare(sampleRate);
    tapeAttackCoefficient = envelopeCoefficient(sampleRate, kTapeAttackMs);
    tapeAttackOneMinus = 1.0f - tapeAttackCoefficient;
    tapeReleaseCoefficient = envelopeCoefficient(sampleRate, kTapeReleaseMs);
    tapeReleaseOneMinus = 1.0f - tapeReleaseCoefficient;
    tapeDampedCoefficient = onePoleLowpassCoefficient(sampleRate, kTapeDampedCutoffHz);
    tapeDampedOneMinus = 1.0f - tapeDampedCoefficient;
    reset();
}

void Processor::reset() {
    for (auto& engine : harmonicEngines)
        engine.reset();
    for (auto& state : shapingStates)
        state = ShapingState{};
    levelMatcher.reset();
    yangCompressor.reset();
    sagEnvelope = 0.0f;
    for (auto& channelStages : tapeStages)
        for (auto& stage : channelStages)
            stage.reset();
    tapeEnvelope = 0.0f;
    linkedDriveMagnitude = 0.0f;
    driftCacheBlock = std::numeric_limits<std::uint64_t>::max();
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
        punishSmoother.setTarget(parameters.punish ? kPunishGain : 1.0f, smoothingSamples);
    }
}

void Processor::skipSilence(std::size_t numSamples) noexcept {
    if (!smoothersInitialized)
        initializeSmoothers();
    for (auto* smoother : { &yinSmoother, &yangSmoother, &inputGainSmoother,
                           &mixSmoother, &outputGainSmoother, &punishSmoother }) {
        const auto count = std::min(numSamples, smoother->remaining);
        for (std::size_t i = 0; i < count; ++i)
            smoother->next();
    }
    for (auto& engine : harmonicEngines)
        engine.skipDrift(numSamples);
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
    punishSmoother.setCurrentAndTarget(parameters.punish ? kPunishGain : 1.0f);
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
        outputGainSmoother.next(),
        punishSmoother.next()
    };
}

template <bool YinActive, bool YangActive>
inline YINYENG_DSP_FORCE_INLINE Processor::ShapedSample Processor::shapeChannel(float input,
                                                 int channel,
                                                 const SmoothedParameters& smoothed,
                                                 float invPunishGain,
                                                 float sagGain) noexcept {
    // Input is a drive trim, not a second output fader. Keep the dry branch
    // at the host level so Mix < 1 can blend colour without feeding the dry
    // signal through the output ceiling merely because the drive is high.
    // The driven copy below still receives the full input trim.
    const auto dry = input;
    const auto driven = input * smoothed.inputGain * smoothed.punishGain;
    float wet = dry;
    float driveMagnitude = std::abs(driven);
    const auto macrosOff = smoothed.yin == 0.0f && smoothed.yang == 0.0f;
    auto& shaping = shapingStates[static_cast<std::size_t>(channel)];
    if (!(macrosOff && shaping.residualAtRest)) {
        shaping.lowpass = lowpassCoefficient * shaping.lowpass + lowpassOneMinus * driven;
        const auto presenceInput = driven - shaping.lowpass * kLowBandGain;

        const auto rectified = std::abs(driven);
        if (rectified > shaping.fastEnvelope)
            shaping.fastEnvelope = envelopeAttackCoefficient * shaping.fastEnvelope + envelopeAttackOneMinus * rectified;
        else
            shaping.fastEnvelope = envelopeReleaseCoefficient * shaping.fastEnvelope + envelopeReleaseOneMinus * rectified;
        if (rectified > shaping.slowEnvelope)
            shaping.slowEnvelope = slowEnvelopeAttackCoefficient * shaping.slowEnvelope + slowEnvelopeAttackOneMinus * rectified;
        else
            shaping.slowEnvelope = envelopeReleaseCoefficient * shaping.slowEnvelope + envelopeReleaseOneMinus * rectified;
        const auto rectifiedLow = std::abs(shaping.lowpass);
        if (rectifiedLow > shaping.lowEnvelope)
            shaping.lowEnvelope = slowEnvelopeAttackCoefficient * shaping.lowEnvelope + slowEnvelopeAttackOneMinus * rectifiedLow;
        else
            shaping.lowEnvelope = envelopeReleaseCoefficient * shaping.lowEnvelope + envelopeReleaseOneMinus * rectifiedLow;

        const auto attack = std::max(0.0f, shaping.fastEnvelope - shaping.slowEnvelope);
        const auto normalizedAttack = std::clamp(
            attack / std::max(shaping.fastEnvelope, 1.0e-4f), 0.0f, 1.0f);

        // Second-order Butterworth (transposed direct-form II).
        const auto driveFiltered = driveLpB0 * presenceInput + shaping.driveLpZ1;
        shaping.driveLpZ1 = driveLpB1 * presenceInput
                          - driveLpA1 * driveFiltered + shaping.driveLpZ2;
        shaping.driveLpZ2 = driveLpB2 * presenceInput - driveLpA2 * driveFiltered;
        const auto shapedInput = driveFiltered * (1.0f - kAttackAttenuation * normalizedAttack);
        driveMagnitude = std::abs(shapedInput);
        const auto evenInput = driveFiltered + kLowBandGain * shaping.lowpass;
        const auto shapedWet = harmonicEngines[static_cast<std::size_t>(channel)]
            .processInline<YinActive, YangActive>(shapedInput, evenInput);
        auto residual = shapedWet - shapedInput;

        // Wave 2-b transformer-flux low band (yin-gated).
        const auto fluxDry = fluxLeakCoefficient * shaping.flux + fluxLeakOneMinus * shaping.lowpass;
        shaping.flux = fluxDry;
        if constexpr (YinActive) {
            const auto fluxSaturated = kFluxDrive * smoothed.yin * (fastTanh(fluxDry) - fluxDry);
            shaping.fluxDcBlock = fluxBlockCoefficient * shaping.fluxDcBlock
                                + fluxBlockOneMinus * fluxSaturated;
            if (fluxStageEnabled)
                residual += fluxSaturated - shaping.fluxDcBlock;
        } else {
            shaping.fluxDcBlock *= fluxBlockCoefficient;
            if (fluxStageEnabled)
                residual -= shaping.fluxDcBlock;
        }

        shaping.residualLow = lowResidualCoefficient * shaping.residualLow + lowResidualOneMinus * residual;
        shaping.residualSub = subResidualCoefficient * shaping.residualSub + subResidualOneMinus * shaping.residualLow;
        constexpr float kInvBassShareSpan = 1.0f / (kBassShareFull - kBassShareNone);
        const auto bassShare = shaping.lowEnvelope / std::max(shaping.slowEnvelope, 1.0e-9f);
        const auto bassBoost = kLowResidualBoost
            * std::clamp((bassShare - kBassShareNone) * kInvBassShareSpan, 0.0f, 1.0f);
        residual += bassBoost * (shaping.residualLow - shaping.residualSub);

        if (analogFinish) [[unlikely]] {
            const auto cutoffMix = std::min(shaping.slowEnvelope * 2.5f, 1.0f);
            const auto dampingCoefficient = finishOpenCoefficient
                * fastExp(finishCutoffLogRatio * cutoffMix);
            shaping.finishLowpass = dampingCoefficient * shaping.finishLowpass
                                  + (1.0f - dampingCoefficient) * residual;
            auto damped = shaping.finishLowpass;
            const auto noiseGate = std::min(shaping.slowEnvelope * 4.0f, 1.0f);
            auto& rng = shaping.noiseState;
            rng = rng * 1664525u + 1013904223u;
            damped += (static_cast<float>(rng >> 8) * (1.0f / 8388608.0f) - 1.0f)
                    * finishNoiseAmplitude * noiseGate;
            residual = damped;
        }

        shaping.plateLowpass = plateLowpassCoefficient * shaping.plateLowpass
                             + plateLowpassOneMinus * residual;
        residual = shaping.plateLowpass;
        shaping.residualAtRest = macrosOff && std::abs(residual) < 1.0e-7f;

        shaping.silentSamples = std::abs(driven) < 1.0e-9f ? shaping.silentSamples + 1 : 0;
        shaping.silenceGain = shaping.silentSamples >= silenceHoldSamples
            ? shaping.silenceGain * silenceFadeCoefficient
            : std::min(1.0f, shaping.silenceGain + silenceRiseStep);
        const auto saggedResidual = sagGain * shaping.silenceGain * residual * invPunishGain;
        wet = dry + saggedResidual;
    }
    return ShapedSample{ dry, wet, driveMagnitude };
}

void Processor::setStereoComponentTolerance(float factor) noexcept {
    harmonicEngines[1].setComponentTolerance(factor);
}

void Processor::processIdleSettledLoop(float* left, float* right, std::size_t numSamples,
                                       bool mono, const SmoothedParameters& smoothed) noexcept {
    const auto driveScale = smoothed.inputGain * smoothed.punishGain;
    const auto invPunishGain = 1.0f / smoothed.punishGain;
    const auto dryMix = 1.0f - smoothed.mix;
    const auto wetMix = smoothed.mix;
    const auto outGain = smoothed.outputGain;
    const auto autoGainOn = parameters.autoGain;

    // Tape is off when this fast path is entered; clear tape envelope and idle states once.
    tapeEnvelope = 0.0f;
    for (std::size_t ch = 0; ch < (mono ? 1u : 2u); ++ch) {
        tapeStages[ch][0].process(0.0f, 0.0f);
        tapeStages[ch][1].process(0.0f, 0.0f);
    }

    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto safeLeft = sanitizedInput(left[index]);
        const auto safeRight = mono ? safeLeft : sanitizedInput(right[index]);
        const auto absLeft = std::abs(safeLeft);
        const auto absRight = mono ? absLeft : std::abs(safeRight);
        const auto maxAbs = std::max(absLeft, absRight);

        sagEnvelope = sagCoefficient * sagEnvelope + sagOneMinus * maxAbs;
        (void) yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
        linkedDriveMagnitude = maxAbs * driveScale;

        const auto dl = static_cast<double>(safeLeft);
        const auto dr = static_cast<double>(safeRight);
        const auto linkedPower = mono ? dl * dl : 0.5 * (dl * dl + dr * dr);
        levelMatcher.observeEnergyInline(linkedPower, linkedPower);
        const auto compensation = levelMatcher.processGainInline(autoGainOn);

        // Keep the bypassed tape-damping poles warm even at zero amount.
        const auto updateTapeLowpass = [this](std::size_t ch, float dry, float wet, float gain,
                                              float compensationGain) noexcept {
            auto& state = shapingStates[ch];
            state.tapeDryLowpass = tapeDampedCoefficient * state.tapeDryLowpass
                                 + tapeDampedOneMinus * (dry * gain);
            state.tapeWetLowpass = tapeDampedCoefficient * state.tapeWetLowpass
                                 + tapeDampedOneMinus * (wet * compensationGain * gain);
        };
        updateTapeLowpass(0, safeLeft, safeLeft, outGain, compensation);
        if (!mono)
            updateTapeLowpass(1, safeRight, safeRight, outGain, compensation);

        const auto scale = outGain * (dryMix + wetMix * compensation);
        left[index] = finalSafetyCeiling(safeLeft * scale);
        if (!mono)
            right[index] = finalSafetyCeiling(safeRight * scale);
    }
}

template <bool YinActive, bool YangActive, bool TapeOn>
void Processor::processSettledLoop(float* left, float* right, std::size_t numSamples,
                                   bool mono, const SmoothedParameters& smoothed) noexcept {
    for (auto& engine : harmonicEngines)
        engine.setMacros(smoothed.yin, smoothed.yang);

    const auto invPunishGain = 1.0f / smoothed.punishGain;
    const auto ceilingAmount = std::min(1.0f, kCeilingMacroSlope * std::max(smoothed.yin, smoothed.yang));
    const auto tapeAmount = TapeOn
        ? std::clamp((smoothed.outputGain - 1.0f) / (kTapeFullGain - 1.0f), 0.0f, 1.0f)
        : 0.0f;
    const auto dryTapeAmount = smoothed.mix == 1.0f ? 0.0f : tapeAmount;
    const auto wetTapeAmount = smoothed.mix == 0.0f ? 0.0f : tapeAmount;
    const auto dryMix = 1.0f - smoothed.mix;
    const auto wetMix = smoothed.mix;
    const auto outGain = smoothed.outputGain;
    const auto autoGainOn = parameters.autoGain;

    if constexpr (!TapeOn) {
        tapeEnvelope = 0.0f;
        for (std::size_t ch = 0; ch < (mono ? 1u : 2u); ++ch) {
            tapeStages[ch][0].process(0.0f, 0.0f);
            tapeStages[ch][1].process(0.0f, 0.0f);
        }
    }

    constexpr std::uint64_t kDriftBlockSamples = 64;
    constexpr double kInvDriftBlock = 1.0 / static_cast<double>(kDriftBlockSamples);
    const std::size_t activeChannels = mono ? 1u : 2u;

    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto safeLeftInput = sanitizedInput(left[index]);
        const auto safeRightInput = mono ? safeLeftInput : sanitizedInput(right[index]);
        const auto safeLeft = std::abs(safeLeftInput);
        const auto safeRight = mono ? safeLeft : std::abs(safeRightInput);
        sagEnvelope = sagCoefficient * sagEnvelope + sagOneMinus * std::max(safeLeft, safeRight);
        const auto sagGain = 1.0f - 0.15f * std::min(sagEnvelope, 1.0f);

        const auto evenGain = yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
        for (std::size_t ch = 0; ch < activeChannels; ++ch) {
            harmonicEngines[ch].setLinkedEnvelopeMagnitude(linkedDriveMagnitude);
            harmonicEngines[ch].setEvenResidualGain(evenGain);
        }

        for (std::size_t ch = 0; ch < activeChannels; ++ch) {
            auto& engine = harmonicEngines[ch];
            const auto driftIdx = engine.nextDriftIndex();
            const auto block = driftIdx >> 6;
            if (block != driftCacheBlock) [[unlikely]] {
                const auto start = block << 6;
                driftCacheStart = HarmonicEngine::evaluateDrift(start, sampleRate);
                driftCacheStep = (static_cast<double>(HarmonicEngine::evaluateDrift(start + kDriftBlockSamples,
                                                                                   sampleRate))
                                  - driftCacheStart) * kInvDriftBlock;
                driftCacheBlock = block;
            }
            const auto offset = static_cast<double>(driftIdx & (kDriftBlockSamples - 1));
            engine.supplyDrift(driftIdx, static_cast<float>(driftCacheStart + driftCacheStep * offset));
        }

        const auto leftShaped = shapeChannel<YinActive, YangActive>(safeLeftInput, 0, smoothed, invPunishGain, sagGain);
        const auto rightShaped = mono
            ? leftShaped
            : shapeChannel<YinActive, YangActive>(safeRightInput, 1, smoothed, invPunishGain, sagGain);
        linkedDriveMagnitude = mono
            ? leftShaped.driveMagnitude
            : std::max(leftShaped.driveMagnitude, rightShaped.driveMagnitude);

        const auto dl = static_cast<double>(leftShaped.dry);
        const auto wl = static_cast<double>(leftShaped.wet);
        const auto linkedDryPower = mono ? dl * dl : 0.5 * (dl * dl + static_cast<double>(rightShaped.dry) * rightShaped.dry);
        const auto linkedWetPower = mono ? wl * wl : 0.5 * (wl * wl + static_cast<double>(rightShaped.wet) * rightShaped.wet);
        levelMatcher.observeEnergyInline(linkedDryPower, linkedWetPower);
        const auto compensation = levelMatcher.processGainInline(autoGainOn);

        if constexpr (TapeOn) {
            auto level = std::max(std::abs(leftShaped.dry), std::abs(compensation * leftShaped.wet));
            if (!mono)
                level = std::max({ level, std::abs(rightShaped.dry), std::abs(compensation * rightShaped.wet) });
            level *= outGain;
            if (level > tapeEnvelope)
                tapeEnvelope = tapeAttackCoefficient * tapeEnvelope + tapeAttackOneMinus * level;
            else
                tapeEnvelope = tapeReleaseCoefficient * tapeEnvelope + tapeReleaseOneMinus * level;
            constexpr float kInvTapeDampingSpan = 1.0f / kTapeDampingSpan;
            const auto tapeDamping = tapeAmount * kTapeDampingDepth
                * std::clamp((tapeEnvelope - kTapeDampingKnee) * kInvTapeDampingSpan, 0.0f, 1.0f);

            const auto dampTape = [this, tapeDamping](float value, float& state) noexcept {
                state = tapeDampedCoefficient * state + tapeDampedOneMinus * value;
                return tapeDamping == 0.0f ? value : value + tapeDamping * (state - value);
            };
            const auto finishCh = [&](const ShapedSample& shaped, std::size_t ch) YINYENG_DSP_FORCE_INLINE noexcept {
                auto& state = shapingStates[ch];
                const auto outputDry = dampTape(
                    tapeStages[ch][0].process(shaped.dry * outGain, dryTapeAmount),
                    state.tapeDryLowpass);
                const auto outputWet = dampTape(
                    tapeStages[ch][1].process(shaped.wet * compensation * outGain, wetTapeAmount),
                    state.tapeWetLowpass);
                const auto limitedWet = ceilingAmount == 0.0f
                    ? outputWet
                    : outputWet * (1.0f - ceilingAmount) + softCeiling(outputWet) * ceilingAmount;
                return finalSafetyCeiling(outputDry * dryMix + limitedWet * wetMix);
            };
            left[index] = finishCh(leftShaped, 0);
            if (!mono)
                right[index] = finishCh(rightShaped, 1);
        } else {
            const auto finishNoTape = [&](const ShapedSample& shaped, std::size_t ch) YINYENG_DSP_FORCE_INLINE noexcept {
                const auto outputDry = shaped.dry * outGain;
                const auto outputWet = shaped.wet * compensation * outGain;
                auto& state = shapingStates[ch];
                state.tapeDryLowpass = tapeDampedCoefficient * state.tapeDryLowpass
                                     + tapeDampedOneMinus * outputDry;
                state.tapeWetLowpass = tapeDampedCoefficient * state.tapeWetLowpass
                                     + tapeDampedOneMinus * outputWet;
                const auto limitedWet = ceilingAmount == 0.0f
                    ? outputWet
                    : outputWet * (1.0f - ceilingAmount) + softCeiling(outputWet) * ceilingAmount;
                return finalSafetyCeiling(outputDry * dryMix + limitedWet * wetMix);
            };
            left[index] = finishNoTape(leftShaped, 0);
            if (!mono)
                right[index] = finishNoTape(rightShaped, 1);
        }
    }
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr || parameters.bypass || numSamples == 0)
        return;

    const ScopedFlushDenormals flushDenormals;

    const auto mono = left == right;
    const auto settled = smoothersInitialized && yinSmoother.settled() && yangSmoother.settled()
        && inputGainSmoother.settled() && mixSmoother.settled()
        && outputGainSmoother.settled() && punishSmoother.settled();

    if (settled) [[likely]] {
        const auto smoothed = nextSmoothedParameters();
        const auto yinOn = smoothed.yin > 0.0f;
        const auto yangOn = smoothed.yang > 0.0f;
        const auto tapeOn = smoothed.outputGain > 1.0f;

        if (!yinOn && !yangOn) {
            if (!tapeOn && shapingStates[0].residualAtRest && (mono || shapingStates[1].residualAtRest)) {
                processIdleSettledLoop(left, right, numSamples, mono, smoothed);
                return;
            }
            if (tapeOn)
                processSettledLoop<false, false, true>(left, right, numSamples, mono, smoothed);
            else
                processSettledLoop<false, false, false>(left, right, numSamples, mono, smoothed);
            return;
        }
        if (tapeOn) {
            if (yinOn && yangOn)
                processSettledLoop<true, true, true>(left, right, numSamples, mono, smoothed);
            else if (yinOn)
                processSettledLoop<true, false, true>(left, right, numSamples, mono, smoothed);
            else
                processSettledLoop<false, true, true>(left, right, numSamples, mono, smoothed);
        } else {
            if (yinOn && yangOn)
                processSettledLoop<true, true, false>(left, right, numSamples, mono, smoothed);
            else if (yinOn)
                processSettledLoop<true, false, false>(left, right, numSamples, mono, smoothed);
            else
                processSettledLoop<false, true, false>(left, right, numSamples, mono, smoothed);
        }
        return;
    }

    // Ramping block: smoothers change per sample.
    constexpr std::uint64_t kDriftBlockSamples = 64;
    constexpr double kInvDriftBlock = 1.0 / static_cast<double>(kDriftBlockSamples);
    const std::size_t activeChannels = mono ? 1u : 2u;

    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto smoothed = nextSmoothedParameters();
        const auto invPunishGain = 1.0f / smoothed.punishGain;
        for (auto& engine : harmonicEngines)
            engine.setMacros(smoothed.yin, smoothed.yang);

        const auto safeLeftInput = sanitizedInput(left[index]);
        const auto safeRightInput = mono ? safeLeftInput : sanitizedInput(right[index]);
        const auto safeLeft = std::abs(safeLeftInput);
        const auto safeRight = mono ? safeLeft : std::abs(safeRightInput);
        sagEnvelope = sagCoefficient * sagEnvelope + sagOneMinus * std::max(safeLeft, safeRight);
        const auto sagGain = 1.0f - 0.15f * std::min(sagEnvelope, 1.0f);

        const auto evenGain = yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
        for (std::size_t ch = 0; ch < activeChannels; ++ch) {
            harmonicEngines[ch].setLinkedEnvelopeMagnitude(linkedDriveMagnitude);
            harmonicEngines[ch].setEvenResidualGain(evenGain);
        }

        for (std::size_t ch = 0; ch < activeChannels; ++ch) {
            auto& engine = harmonicEngines[ch];
            const auto driftIdx = engine.nextDriftIndex();
            const auto block = driftIdx >> 6;
            if (block != driftCacheBlock) [[unlikely]] {
                const auto start = block << 6;
                driftCacheStart = HarmonicEngine::evaluateDrift(start, sampleRate);
                driftCacheStep = (static_cast<double>(HarmonicEngine::evaluateDrift(start + kDriftBlockSamples,
                                                                                   sampleRate))
                                  - driftCacheStart) * kInvDriftBlock;
                driftCacheBlock = block;
            }
            const auto offset = static_cast<double>(driftIdx & (kDriftBlockSamples - 1));
            engine.supplyDrift(driftIdx, static_cast<float>(driftCacheStart + driftCacheStep * offset));
        }

        const auto leftShaped = shapeChannel<true, true>(safeLeftInput, 0, smoothed, invPunishGain, sagGain);
        const auto rightShaped = mono
            ? leftShaped
            : shapeChannel<true, true>(safeRightInput, 1, smoothed, invPunishGain, sagGain);
        linkedDriveMagnitude = mono
            ? leftShaped.driveMagnitude
            : std::max(leftShaped.driveMagnitude, rightShaped.driveMagnitude);

        const auto dl = static_cast<double>(leftShaped.dry);
        const auto wl = static_cast<double>(leftShaped.wet);
        const auto linkedDryPower = mono ? dl * dl : 0.5 * (dl * dl + static_cast<double>(rightShaped.dry) * rightShaped.dry);
        const auto linkedWetPower = mono ? wl * wl : 0.5 * (wl * wl + static_cast<double>(rightShaped.wet) * rightShaped.wet);
        levelMatcher.observeEnergyInline(linkedDryPower, linkedWetPower);
        const auto compensation = levelMatcher.processGainInline(parameters.autoGain);

        const auto ceilingAmount = std::min(1.0f, kCeilingMacroSlope * std::max(smoothed.yin, smoothed.yang));
        const auto tapeAmount = std::clamp((smoothed.outputGain - 1.0f) / (kTapeFullGain - 1.0f), 0.0f, 1.0f);
        auto tapeDamping = 0.0f;
        if (tapeAmount > 0.0f) {
            auto level = std::max(std::abs(leftShaped.dry), std::abs(compensation * leftShaped.wet));
            if (!mono)
                level = std::max({ level, std::abs(rightShaped.dry), std::abs(compensation * rightShaped.wet) });
            level *= smoothed.outputGain;
            if (level > tapeEnvelope)
                tapeEnvelope = tapeAttackCoefficient * tapeEnvelope + tapeAttackOneMinus * level;
            else
                tapeEnvelope = tapeReleaseCoefficient * tapeEnvelope + tapeReleaseOneMinus * level;
            tapeDamping = tapeAmount * kTapeDampingDepth * std::clamp((tapeEnvelope - kTapeDampingKnee) / kTapeDampingSpan, 0.0f, 1.0f);
        } else {
            tapeEnvelope = 0.0f;
        }
        const auto dampTape = [this, tapeDamping](float value, float& state) noexcept {
            state = tapeDampedCoefficient * state + tapeDampedOneMinus * value;
            return tapeDamping == 0.0f ? value : value + tapeDamping * (state - value);
        };
        const auto finishChannel = [this, smoothed, compensation, ceilingAmount, tapeAmount, &dampTape](
                                       const ShapedSample& shaped, std::size_t channel) YINYENG_DSP_FORCE_INLINE noexcept {
            auto& state = shapingStates[channel];
            const auto dryTapeAmount = smoothed.mix == 1.0f ? 0.0f : tapeAmount;
            const auto wetTapeAmount = smoothed.mix == 0.0f ? 0.0f : tapeAmount;
            const auto compensatedWet = shaped.wet * compensation;
            const auto outputDry = dampTape(
                tapeStages[channel][0].process(shaped.dry * smoothed.outputGain, dryTapeAmount),
                state.tapeDryLowpass);
            const auto outputWet = dampTape(
                tapeStages[channel][1].process(compensatedWet * smoothed.outputGain, wetTapeAmount),
                state.tapeWetLowpass);
            const auto limitedWet = ceilingAmount == 0.0f
                ? outputWet
                : outputWet * (1.0f - ceilingAmount) + softCeiling(outputWet) * ceilingAmount;
            const auto mixed = outputDry * (1.0f - smoothed.mix) + limitedWet * smoothed.mix;
            return finalSafetyCeiling(mixed);
        };

        left[index] = finishChannel(leftShaped, 0);
        if (!mono)
            right[index] = finishChannel(rightShaped, 1);
    }
}

float applyOutputCeiling(float value) noexcept {
    return ceilingWithKnee(value, kBoundaryKneeTop, kBoundaryRange);
}

void applyOutputCeilingBlock(float* samples, std::size_t numSamples) noexcept {
    for (std::size_t i = 0; i < numSamples; ++i)
        samples[i] = ceilingWithKnee(samples[i], kBoundaryKneeTop, kBoundaryRange);
}

} // namespace yinyeng
