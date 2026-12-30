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
    const auto driveLp = butterworthLowpass(sampleRate, kHarmonicDriveLowpassHz);
    driveLpB0 = driveLp.b0;
    driveLpB1 = driveLp.b1;
    driveLpB2 = driveLp.b2;
    driveLpA1 = driveLp.a1;
    driveLpA2 = driveLp.a2;
    // The output-stage bandwidth limit trims residual hash without dulling the audible band.
    plateLowpassCoefficient = onePoleLowpassCoefficient(sampleRate, kPlateLowpassHz);
    lowResidualCoefficient = onePoleLowpassCoefficient(sampleRate, kLowResidualHz);
    subResidualCoefficient = onePoleLowpassCoefficient(sampleRate, kSubResidualHz);
    envelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs);
    envelopeReleaseCoefficient = envelopeCoefficient(sampleRate, kReleaseTimeMs);
    slowEnvelopeAttackCoefficient = envelopeCoefficient(sampleRate, kAttackTimeMs * 8.0f);
    sagCoefficient = onePoleLowpassCoefficient(sampleRate, kSagFollowerCutoffHz);
    fluxLeakCoefficient = onePoleLowpassCoefficient(sampleRate, kFluxCutoffHz);
    fluxBlockCoefficient = envelopeCoefficient(sampleRate, kFluxBlockTimeMs);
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
    tapeReleaseCoefficient = envelopeCoefficient(sampleRate, kTapeReleaseMs);
    tapeDampedCoefficient = onePoleLowpassCoefficient(sampleRate, kTapeDampedCutoffHz);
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
        analogFinishSmoother.setTarget(parameters.analogFinish ? 1.0f : 0.0f, smoothingSamples);
    }
}

void Processor::skipSilence(std::size_t numSamples) noexcept {
    if (!smoothersInitialized)
        initializeSmoothers();
    for (auto* smoother : { &yinSmoother, &yangSmoother, &inputGainSmoother,
                           &mixSmoother, &outputGainSmoother, &punishSmoother,
                           &analogFinishSmoother }) {
        const auto count = std::min(numSamples, smoother->remaining);
        for (std::size_t i = 0; i < count; ++i)
            smoother->next();
    }
    if (analogFinishSmoother.settled() && analogFinishSmoother.current == 0.0f) {
        for (auto& state : shapingStates) {
            state.finishActive = false;
            state.finishLowpass = 0.0f;
        }
    }
    for (auto& engine : harmonicEngines) {
        engine.skipDrift(numSamples);
        engine.clearSkippedSilenceState();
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
    punishSmoother.setCurrentAndTarget(parameters.punish ? kPunishGain : 1.0f);
    analogFinishSmoother.setCurrentAndTarget(parameters.analogFinish ? 1.0f : 0.0f);
    for (auto& state : shapingStates)
        state.finishActive = parameters.analogFinish;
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
        punishSmoother.next(),
        analogFinishSmoother.next()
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
        shaping.lowpass = driven + lowpassCoefficient * (shaping.lowpass - driven);
        const auto presenceInput = driven - shaping.lowpass * kLowBandGain;

        const auto rectified = std::abs(driven);
        if (rectified > shaping.fastEnvelope)
            shaping.fastEnvelope = rectified + envelopeAttackCoefficient * (shaping.fastEnvelope - rectified);
        else
            shaping.fastEnvelope = rectified + envelopeReleaseCoefficient * (shaping.fastEnvelope - rectified);
        if (rectified > shaping.slowEnvelope)
            shaping.slowEnvelope = rectified + slowEnvelopeAttackCoefficient * (shaping.slowEnvelope - rectified);
        else
            shaping.slowEnvelope = rectified + envelopeReleaseCoefficient * (shaping.slowEnvelope - rectified);
        const auto rectifiedLow = std::abs(shaping.lowpass);
        if (rectifiedLow > shaping.lowEnvelope)
            shaping.lowEnvelope = rectifiedLow + slowEnvelopeAttackCoefficient * (shaping.lowEnvelope - rectifiedLow);
        else
            shaping.lowEnvelope = rectifiedLow + envelopeReleaseCoefficient * (shaping.lowEnvelope - rectifiedLow);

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
        const auto fluxDry = shaping.lowpass + fluxLeakCoefficient * (shaping.flux - shaping.lowpass);
        shaping.flux = fluxDry;
        if constexpr (YinActive) {
            const auto fluxSaturated = kFluxDrive * smoothed.yin * (fastTanh(fluxDry) - fluxDry);
            shaping.fluxDcBlock = fluxSaturated
                                + fluxBlockCoefficient * (shaping.fluxDcBlock - fluxSaturated);
            if (fluxStageEnabled)
                residual += fluxSaturated - shaping.fluxDcBlock;
        } else {
            shaping.fluxDcBlock *= fluxBlockCoefficient;
            if (fluxStageEnabled)
                residual -= shaping.fluxDcBlock;
        }

        shaping.residualLow = residual + lowResidualCoefficient * (shaping.residualLow - residual);
        shaping.residualSub = shaping.residualLow + subResidualCoefficient * (shaping.residualSub - shaping.residualLow);
        constexpr float kInvBassShareSpan = 1.0f / (kBassShareFull - kBassShareNone);
        const auto bassShare = shaping.lowEnvelope / std::max(shaping.slowEnvelope, 1.0e-9f);
        const auto bassBoost = kLowResidualBoost
            * std::clamp((bassShare - kBassShareNone) * kInvBassShareSpan, 0.0f, 1.0f);
        residual += bassBoost * (shaping.residualLow - shaping.residualSub);

        if (smoothed.analogFinishMix > 0.0f) [[unlikely]] {
            if (!shaping.finishActive) {
                shaping.finishLowpass = residual;
                shaping.finishActive = true;
            }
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
            residual = smoothed.analogFinishMix < 1.0f
                ? residual + smoothed.analogFinishMix * (damped - residual)
                : damped;
        } else if (shaping.finishActive) [[unlikely]] {
            shaping.finishActive = false;
            shaping.finishLowpass = 0.0f;
        }

        shaping.plateLowpass = residual + plateLowpassCoefficient * (shaping.plateLowpass - residual);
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

template <bool YinActive, bool YangActive>
inline YINYENG_DSP_FORCE_INLINE void Processor::shapeStereo(float inputL, float inputR,
                                                            const SmoothedParameters& smoothed,
                                                            float invPunishGain, float sagGain,
                                                            ShapedSample& outL, ShapedSample& outR) noexcept {
#if !YINYENG_DSP_NEON
    outL = shapeChannel<YinActive, YangActive>(inputL, 0, smoothed, invPunishGain, sagGain);
    outR = shapeChannel<YinActive, YangActive>(inputR, 1, smoothed, invPunishGain, sagGain);
#else
    auto& stL = shapingStates[0];
    auto& stR = shapingStates[1];
    const auto driveGain = smoothed.inputGain * smoothed.punishGain;
    const float dryArr[2] = { inputL, inputR };
    const float32x2_t dryV = vld1_f32(dryArr);
    const float32x2_t drivenV = vmul_n_f32(dryV, driveGain);
    const auto macrosOff = smoothed.yin == 0.0f && smoothed.yang == 0.0f;
    if (macrosOff && stL.residualAtRest && stR.residualAtRest) [[unlikely]] {
        outL = { inputL, inputL, std::abs(vget_lane_f32(drivenV, 0)) };
        outR = { inputR, inputR, std::abs(vget_lane_f32(drivenV, 1)) };
        return;
    }

    const float lpOldArr[2] = { stL.lowpass, stR.lowpass };
    const float32x2_t lpV = vfma_n_f32(drivenV, vsub_f32(vld1_f32(lpOldArr), drivenV), lowpassCoefficient);
    stL.lowpass = vget_lane_f32(lpV, 0);
    stR.lowpass = vget_lane_f32(lpV, 1);

    const float32x2_t presV = vfms_n_f32(drivenV, lpV, kLowBandGain);
    const float32x2_t rectV = vabs_f32(drivenV);
    const float32x2_t rectLowV = vabs_f32(lpV);

    const float feOldArr[2] = { stL.fastEnvelope, stR.fastEnvelope };
    const float seOldArr[2] = { stL.slowEnvelope, stR.slowEnvelope };
    const float leOldArr[2] = { stL.lowEnvelope, stR.lowEnvelope };
    const float32x2_t feOld = vld1_f32(feOldArr);
    const float32x2_t seOld = vld1_f32(seOldArr);
    const float32x2_t leOld = vld1_f32(leOldArr);

    const float32x2_t feCoeff = vbsl_f32(vcgt_f32(rectV, feOld), vdup_n_f32(envelopeAttackCoefficient),
                                         vdup_n_f32(envelopeReleaseCoefficient));
    const float32x2_t seCoeff = vbsl_f32(vcgt_f32(rectV, seOld), vdup_n_f32(slowEnvelopeAttackCoefficient),
                                         vdup_n_f32(envelopeReleaseCoefficient));
    const float32x2_t leCoeff = vbsl_f32(vcgt_f32(rectLowV, leOld), vdup_n_f32(slowEnvelopeAttackCoefficient),
                                         vdup_n_f32(envelopeReleaseCoefficient));

    const float32x2_t feV = vfma_f32(rectV, vsub_f32(feOld, rectV), feCoeff);
    const float32x2_t seV = vfma_f32(rectV, vsub_f32(seOld, rectV), seCoeff);
    const float32x2_t leV = vfma_f32(rectLowV, vsub_f32(leOld, rectLowV), leCoeff);
    stL.fastEnvelope = vget_lane_f32(feV, 0); stR.fastEnvelope = vget_lane_f32(feV, 1);
    stL.slowEnvelope = vget_lane_f32(seV, 0); stR.slowEnvelope = vget_lane_f32(seV, 1);
    stL.lowEnvelope = vget_lane_f32(leV, 0);  stR.lowEnvelope = vget_lane_f32(leV, 1);

    const float32x2_t atkV = vmax_f32(vsub_f32(feV, seV), vdup_n_f32(0.0f));
    const float32x2_t normAtkV = vmin_f32(vdiv_f32(atkV, vmax_f32(feV, vdup_n_f32(1.0e-4f))), vdup_n_f32(1.0f));

    // Second-order Butterworth (transposed direct-form II), both channels in parallel.
    const float z1Arr[2] = { stL.driveLpZ1, stR.driveLpZ1 };
    const float z2Arr[2] = { stL.driveLpZ2, stR.driveLpZ2 };
    const float32x2_t dfV = vfma_n_f32(vld1_f32(z1Arr), presV, driveLpB0);
    const float32x2_t newZ1 = vfms_n_f32(vfma_n_f32(vld1_f32(z2Arr), presV, driveLpB1), dfV, driveLpA1);
    const float32x2_t newZ2 = vfms_n_f32(vmul_n_f32(presV, driveLpB2), dfV, driveLpA2);
    stL.driveLpZ1 = vget_lane_f32(newZ1, 0); stR.driveLpZ1 = vget_lane_f32(newZ1, 1);
    stL.driveLpZ2 = vget_lane_f32(newZ2, 0); stR.driveLpZ2 = vget_lane_f32(newZ2, 1);

    const float32x2_t shapedInV = vmul_f32(dfV, vfms_n_f32(vdup_n_f32(1.0f), normAtkV, kAttackAttenuation));
    const float32x2_t evenInV = vfma_n_f32(dfV, lpV, kLowBandGain);
    const float32x2_t driveMagV = vabs_f32(shapedInV);

    float shapedWetL = 0.0f, shapedWetR = 0.0f;
    HarmonicEngine::processStereoInline<YinActive, YangActive>(
        harmonicEngines[0], harmonicEngines[1],
        vget_lane_f32(shapedInV, 0), vget_lane_f32(evenInV, 0),
        vget_lane_f32(shapedInV, 1), vget_lane_f32(evenInV, 1),
        shapedWetL, shapedWetR);
    const float swArr[2] = { shapedWetL, shapedWetR };
    float32x2_t resV = vsub_f32(vld1_f32(swArr), shapedInV);

    // Wave 2-b transformer-flux low band (yin-gated), both channels in parallel.
    const float fxArr[2] = { stL.flux, stR.flux };
    const float fdcArr[2] = { stL.fluxDcBlock, stR.fluxDcBlock };
    const float32x2_t fluxDryV = vfma_n_f32(lpV, vsub_f32(vld1_f32(fxArr), lpV), fluxLeakCoefficient);
    stL.flux = vget_lane_f32(fluxDryV, 0); stR.flux = vget_lane_f32(fluxDryV, 1);
    if constexpr (YinActive) {
        const float32x2_t fluxSatV = vmul_n_f32(vsub_f32(fastTanh2(fluxDryV), fluxDryV), kFluxDrive * smoothed.yin);
        const float32x2_t fdcV = vfma_n_f32(fluxSatV, vsub_f32(vld1_f32(fdcArr), fluxSatV), fluxBlockCoefficient);
        stL.fluxDcBlock = vget_lane_f32(fdcV, 0); stR.fluxDcBlock = vget_lane_f32(fdcV, 1);
        if (fluxStageEnabled) [[likely]]
            resV = vadd_f32(resV, vsub_f32(fluxSatV, fdcV));
    } else {
        const float32x2_t fdcV = vmul_n_f32(vld1_f32(fdcArr), fluxBlockCoefficient);
        stL.fluxDcBlock = vget_lane_f32(fdcV, 0); stR.fluxDcBlock = vget_lane_f32(fdcV, 1);
        if (fluxStageEnabled) [[likely]]
            resV = vsub_f32(resV, fdcV);
    }

    const float rlArr[2] = { stL.residualLow, stR.residualLow };
    const float rsArr[2] = { stL.residualSub, stR.residualSub };
    const float32x2_t rlV = vfma_n_f32(resV, vsub_f32(vld1_f32(rlArr), resV), lowResidualCoefficient);
    const float32x2_t rsV = vfma_n_f32(rlV, vsub_f32(vld1_f32(rsArr), rlV), subResidualCoefficient);
    stL.residualLow = vget_lane_f32(rlV, 0); stR.residualLow = vget_lane_f32(rlV, 1);
    stL.residualSub = vget_lane_f32(rsV, 0); stR.residualSub = vget_lane_f32(rsV, 1);

    constexpr float kInvBassShareSpan = 1.0f / (kBassShareFull - kBassShareNone);
    const float32x2_t bassShareV = vdiv_f32(leV, vmax_f32(seV, vdup_n_f32(1.0e-9f)));
    const float32x2_t bassNormV = vmin_f32(vmax_f32(vmul_n_f32(vsub_f32(bassShareV, vdup_n_f32(kBassShareNone)),
                                                               kInvBassShareSpan),
                                                    vdup_n_f32(0.0f)),
                                           vdup_n_f32(1.0f));
    resV = vfma_f32(resV, vmul_n_f32(bassNormV, kLowResidualBoost), vsub_f32(rlV, rsV));

    if (smoothed.analogFinishMix > 0.0f) [[unlikely]] {
        const auto finishMix = smoothed.analogFinishMix;
        auto applyFinish = [&](float r, ShapingState& st) noexcept {
            if (!st.finishActive) {
                st.finishLowpass = r;
                st.finishActive = true;
            }
            const auto cutoffMix = std::min(st.slowEnvelope * 2.5f, 1.0f);
            const auto dampingCoefficient = finishOpenCoefficient * fastExp(finishCutoffLogRatio * cutoffMix);
            st.finishLowpass = dampingCoefficient * st.finishLowpass + (1.0f - dampingCoefficient) * r;
            auto damped = st.finishLowpass;
            const auto noiseGate = std::min(st.slowEnvelope * 4.0f, 1.0f);
            st.noiseState = st.noiseState * 1664525u + 1013904223u;
            damped += (static_cast<float>(st.noiseState >> 8) * (1.0f / 8388608.0f) - 1.0f)
                    * finishNoiseAmplitude * noiseGate;
            return finishMix < 1.0f ? r + finishMix * (damped - r) : damped;
        };
        const float afArr[2] = { applyFinish(vget_lane_f32(resV, 0), stL),
                                 applyFinish(vget_lane_f32(resV, 1), stR) };
        resV = vld1_f32(afArr);
    } else if (stL.finishActive || stR.finishActive) [[unlikely]] {
        stL.finishActive = false;
        stL.finishLowpass = 0.0f;
        stR.finishActive = false;
        stR.finishLowpass = 0.0f;
    }

    const float plArr[2] = { stL.plateLowpass, stR.plateLowpass };
    resV = vfma_n_f32(resV, vsub_f32(vld1_f32(plArr), resV), plateLowpassCoefficient);
    const float resL = vget_lane_f32(resV, 0), resR = vget_lane_f32(resV, 1);
    stL.plateLowpass = resL; stR.plateLowpass = resR;
    stL.residualAtRest = macrosOff && std::abs(resL) < 1.0e-7f;
    stR.residualAtRest = macrosOff && std::abs(resR) < 1.0e-7f;

    stL.silentSamples = vget_lane_f32(rectV, 0) < 1.0e-9f ? stL.silentSamples + 1 : 0;
    stR.silentSamples = vget_lane_f32(rectV, 1) < 1.0e-9f ? stR.silentSamples + 1 : 0;
    stL.silenceGain = stL.silentSamples >= silenceHoldSamples
        ? stL.silenceGain * silenceFadeCoefficient
        : std::min(1.0f, stL.silenceGain + silenceRiseStep);
    stR.silenceGain = stR.silentSamples >= silenceHoldSamples
        ? stR.silenceGain * silenceFadeCoefficient
        : std::min(1.0f, stR.silenceGain + silenceRiseStep);

    const float sgArr[2] = { stL.silenceGain, stR.silenceGain };
    const float32x2_t wetV = vfma_f32(dryV, vmul_n_f32(vld1_f32(sgArr), sagGain * invPunishGain), resV);
    outL = { inputL, vget_lane_f32(wetV, 0), vget_lane_f32(driveMagV, 0) };
    outR = { inputR, vget_lane_f32(wetV, 1), vget_lane_f32(driveMagV, 1) };
#endif
}

void Processor::setStereoComponentTolerance(float factor) noexcept {
    harmonicEngines[1].setComponentTolerance(factor);
}

inline YINYENG_DSP_FORCE_INLINE void Processor::clearTape(std::size_t activeChannels) noexcept {
    tapeEnvelope = 0.0f;
    for (std::size_t ch = 0; ch < activeChannels; ++ch) {
        tapeStages[ch][0].process(0.0f, 0.0f);
        tapeStages[ch][1].process(0.0f, 0.0f);
    }
}

inline YINYENG_DSP_FORCE_INLINE void Processor::updateTapeLowpass(std::size_t channel, float dry, float wet,
                                                                   float gain, float compensationGain) noexcept {
    auto& state = shapingStates[channel];
    const auto scaledDry = dry * gain;
    const auto scaledWet = wet * compensationGain * gain;
    state.tapeDryLowpass = scaledDry + tapeDampedCoefficient * (state.tapeDryLowpass - scaledDry);
    state.tapeWetLowpass = scaledWet + tapeDampedCoefficient * (state.tapeWetLowpass - scaledWet);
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
    clearTape(mono ? 1u : 2u);

    for (std::size_t index = 0; index < numSamples; ++index) {
        const auto safeLeft = sanitizedInput(left[index]);
        const auto safeRight = mono ? safeLeft : sanitizedInput(right[index]);
        const auto absLeft = std::abs(safeLeft);
        const auto absRight = mono ? absLeft : std::abs(safeRight);
        const auto maxAbs = std::max(absLeft, absRight);

        sagEnvelope = maxAbs + sagCoefficient * (sagEnvelope - maxAbs);
        (void) yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
        linkedDriveMagnitude = maxAbs * driveScale;

        const auto dl = static_cast<double>(safeLeft);
        const auto dr = static_cast<double>(safeRight);
        const auto linkedPower = mono ? dl * dl : 0.5 * (dl * dl + dr * dr);
        levelMatcher.observeEnergyInline(linkedPower, linkedPower);
        const auto compensation = levelMatcher.processGainInline(autoGainOn);

        // Keep the bypassed tape-damping poles warm even at zero amount.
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
        clearTape(mono ? 1u : 2u);
    } else {
        const std::size_t chCount = mono ? 1u : 2u;
        if (dryTapeAmount == 0.0f) {
            for (std::size_t ch = 0; ch < chCount; ++ch)
                tapeStages[ch][0].process(0.0f, 0.0f);
        }
        if (wetTapeAmount == 0.0f) {
            for (std::size_t ch = 0; ch < chCount; ++ch)
                tapeStages[ch][1].process(0.0f, 0.0f);
        }
    }

    constexpr std::uint64_t kDriftBlockSamples = 64;
    constexpr double kInvDriftBlock = 1.0 / static_cast<double>(kDriftBlockSamples);
    const std::size_t activeChannels = mono ? 1u : 2u;

    if constexpr (!TapeOn) {
        for (std::size_t index = 0; index < numSamples; ++index) {
            const auto safeLeftInput = sanitizedInput(left[index]);
            const auto safeRightInput = mono ? safeLeftInput : sanitizedInput(right[index]);
            const auto safeLeft = std::abs(safeLeftInput);
            const auto safeRight = mono ? safeLeft : std::abs(safeRightInput);
            const auto sagTarget = std::max(safeLeft, safeRight);
            sagEnvelope = sagTarget + sagCoefficient * (sagEnvelope - sagTarget);
            const auto sagGain = 1.0f - 0.15f * std::min(sagEnvelope, 1.0f);

            const auto evenGain = yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
            for (std::size_t ch = 0; ch < activeChannels; ++ch) {
                harmonicEngines[ch].setLinkedEnvelopeMagnitude(linkedDriveMagnitude);
                harmonicEngines[ch].setEvenResidualGain(evenGain);
            }

            {
                const auto driftIdx = harmonicEngines[0].nextDriftIndex();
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
                const auto driftVal = static_cast<float>(driftCacheStart + driftCacheStep * offset);
                harmonicEngines[0].supplyDrift(driftIdx, driftVal);
                if (!mono)
                    harmonicEngines[1].supplyDrift(harmonicEngines[1].nextDriftIndex(), driftVal);
            }

            ShapedSample leftShaped, rightShaped;
            if (mono) {
                leftShaped = shapeChannel<YinActive, YangActive>(safeLeftInput, 0, smoothed, invPunishGain, sagGain);
                rightShaped = leftShaped;
                linkedDriveMagnitude = leftShaped.driveMagnitude;
            } else {
                shapeStereo<YinActive, YangActive>(safeLeftInput, safeRightInput, smoothed, invPunishGain, sagGain,
                                                   leftShaped, rightShaped);
                linkedDriveMagnitude = std::max(leftShaped.driveMagnitude, rightShaped.driveMagnitude);
            }

            const auto dl = static_cast<double>(leftShaped.dry);
            const auto wl = static_cast<double>(leftShaped.wet);
            const auto linkedDryPower = mono ? dl * dl : 0.5 * (dl * dl + static_cast<double>(rightShaped.dry) * rightShaped.dry);
            const auto linkedWetPower = mono ? wl * wl : 0.5 * (wl * wl + static_cast<double>(rightShaped.wet) * rightShaped.wet);
            levelMatcher.observeEnergyInline(linkedDryPower, linkedWetPower);
            const auto compensation = levelMatcher.processGainInline(autoGainOn);

            const auto finishNoTape = [&](const ShapedSample& shaped, std::size_t ch) YINYENG_DSP_FORCE_INLINE noexcept {
                const auto outputDry = shaped.dry * outGain;
                const auto outputWet = shaped.wet * compensation * outGain;
                updateTapeLowpass(ch, shaped.dry, shaped.wet, outGain, compensation);
                const auto limitedWet = ceilingAmount == 0.0f
                    ? outputWet
                    : outputWet * (1.0f - ceilingAmount) + softCeiling(outputWet) * ceilingAmount;
                return finalSafetyCeiling(outputDry * dryMix + limitedWet * wetMix);
            };
            left[index] = finishNoTape(leftShaped, 0);
            if (!mono)
                right[index] = finishNoTape(rightShaped, 1);
        }
    } else {
        // Strip-mine tape processing in L1-hot 128-sample stack tiles so the harmonic loop stays
        // 100% inlined with zero register spills and JilesAthertonTape runs stereo block-interleaved.
        constexpr std::size_t kTapeTile = 128;
        constexpr float kInvTapeDampingSpan = 1.0f / kTapeDampingSpan;
        alignas(16) float dryL[kTapeTile];
        alignas(16) float dryR[kTapeTile];
        alignas(16) float wetL[kTapeTile];
        alignas(16) float wetR[kTapeTile];
        alignas(16) float dampTile[kTapeTile];

        for (std::size_t base = 0; base < numSamples; base += kTapeTile) {
            const auto tile = std::min(kTapeTile, numSamples - base);
            for (std::size_t i = 0; i < tile; ++i) {
                const auto index = base + i;
                const auto safeLeftInput = sanitizedInput(left[index]);
                const auto safeRightInput = mono ? safeLeftInput : sanitizedInput(right[index]);
                const auto safeLeft = std::abs(safeLeftInput);
                const auto safeRight = mono ? safeLeft : std::abs(safeRightInput);
                const auto sagTarget = std::max(safeLeft, safeRight);
                sagEnvelope = sagTarget + sagCoefficient * (sagEnvelope - sagTarget);
                const auto sagGain = 1.0f - 0.15f * std::min(sagEnvelope, 1.0f);

                const auto evenGain = yangCompressor.nextGainInline(linkedDriveMagnitude * invPunishGain);
                for (std::size_t ch = 0; ch < activeChannels; ++ch) {
                    harmonicEngines[ch].setLinkedEnvelopeMagnitude(linkedDriveMagnitude);
                    harmonicEngines[ch].setEvenResidualGain(evenGain);
                }

                {
                    const auto driftIdx = harmonicEngines[0].nextDriftIndex();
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
                    const auto driftVal = static_cast<float>(driftCacheStart + driftCacheStep * offset);
                    harmonicEngines[0].supplyDrift(driftIdx, driftVal);
                    if (!mono)
                        harmonicEngines[1].supplyDrift(harmonicEngines[1].nextDriftIndex(), driftVal);
                }

                ShapedSample leftShaped, rightShaped;
                if (mono) {
                    leftShaped = shapeChannel<YinActive, YangActive>(safeLeftInput, 0, smoothed, invPunishGain, sagGain);
                    rightShaped = leftShaped;
                    linkedDriveMagnitude = leftShaped.driveMagnitude;
                } else {
                    shapeStereo<YinActive, YangActive>(safeLeftInput, safeRightInput, smoothed, invPunishGain, sagGain,
                                                       leftShaped, rightShaped);
                    linkedDriveMagnitude = std::max(leftShaped.driveMagnitude, rightShaped.driveMagnitude);
                }

                const auto dl = static_cast<double>(leftShaped.dry);
                const auto wl = static_cast<double>(leftShaped.wet);
                const auto linkedDryPower = mono ? dl * dl : 0.5 * (dl * dl + static_cast<double>(rightShaped.dry) * rightShaped.dry);
                const auto linkedWetPower = mono ? wl * wl : 0.5 * (wl * wl + static_cast<double>(rightShaped.wet) * rightShaped.wet);
                levelMatcher.observeEnergyInline(linkedDryPower, linkedWetPower);
                const auto compensation = levelMatcher.processGainInline(autoGainOn);

                const auto scaledDryL = leftShaped.dry * outGain;
                const auto scaledWetL = leftShaped.wet * compensation * outGain;
                dryL[i] = scaledDryL;
                wetL[i] = scaledWetL;

                auto level = std::max(std::abs(scaledDryL), std::abs(scaledWetL));
                if (!mono) {
                    const auto scaledDryR = rightShaped.dry * outGain;
                    const auto scaledWetR = rightShaped.wet * compensation * outGain;
                    dryR[i] = scaledDryR;
                    wetR[i] = scaledWetR;
                    level = std::max({ level, std::abs(scaledDryR), std::abs(scaledWetR) });
                }
                if (level > tapeEnvelope)
                    tapeEnvelope = level + tapeAttackCoefficient * (tapeEnvelope - level);
                else
                    tapeEnvelope = level + tapeReleaseCoefficient * (tapeEnvelope - level);
                dampTile[i] = tapeAmount * kTapeDampingDepth
                    * std::clamp((tapeEnvelope - kTapeDampingKnee) * kInvTapeDampingSpan, 0.0f, 1.0f);
            }

            if (mono) {
                if (dryTapeAmount > 0.0f)
                    tapeStages[0][0].process(dryL, tile, dryTapeAmount);
                if (wetTapeAmount > 0.0f)
                    tapeStages[0][1].process(wetL, tile, wetTapeAmount);
            } else {
                if (dryTapeAmount > 0.0f)
                    JilesAthertonTape::processStereo(tapeStages[0][0], tapeStages[1][0], dryL, dryR, tile, dryTapeAmount);
                if (wetTapeAmount > 0.0f)
                    JilesAthertonTape::processStereo(tapeStages[0][1], tapeStages[1][1], wetL, wetR, tile, wetTapeAmount);
            }

            auto& stL = shapingStates[0];
            auto& stR = shapingStates[1];
            const auto finishSample = [&](float dryVal, float wetVal, float td, ShapingState& st) YINYENG_DSP_FORCE_INLINE noexcept {
                st.tapeDryLowpass = dryVal + tapeDampedCoefficient * (st.tapeDryLowpass - dryVal);
                const auto outDry = td == 0.0f ? dryVal : dryVal + td * (st.tapeDryLowpass - dryVal);
                st.tapeWetLowpass = wetVal + tapeDampedCoefficient * (st.tapeWetLowpass - wetVal);
                const auto outWet = td == 0.0f ? wetVal : wetVal + td * (st.tapeWetLowpass - wetVal);
                const auto limitedWet = ceilingAmount == 0.0f
                    ? outWet
                    : outWet * (1.0f - ceilingAmount) + softCeiling(outWet) * ceilingAmount;
                return finalSafetyCeiling(outDry * dryMix + limitedWet * wetMix);
            };
            for (std::size_t i = 0; i < tile; ++i) {
                const auto td = dampTile[i];
                left[base + i] = finishSample(dryL[i], wetL[i], td, stL);
                if (!mono)
                    right[base + i] = finishSample(dryR[i], wetR[i], td, stR);
            }
        }
    }
    if (!mono)
        harmonicEngines[1].syncLinkedStateFrom(harmonicEngines[0]);
}

void Processor::processStereo(float* left, float* right, std::size_t numSamples) {
    if (left == nullptr || right == nullptr || parameters.bypass || numSamples == 0)
        return;

    const ScopedFlushDenormals flushDenormals;

    const auto mono = left == right;
    const auto settled = smoothersInitialized && yinSmoother.settled() && yangSmoother.settled()
        && inputGainSmoother.settled() && mixSmoother.settled()
        && outputGainSmoother.settled() && punishSmoother.settled()
        && analogFinishSmoother.settled();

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
        const auto sagTarget = std::max(safeLeft, safeRight);
        sagEnvelope = sagTarget + sagCoefficient * (sagEnvelope - sagTarget);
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

        ShapedSample leftShaped, rightShaped;
        const auto shapeSample = [&]<bool YinActive, bool YangActive>() noexcept {
            leftShaped = shapeChannel<YinActive, YangActive>(safeLeftInput, 0, smoothed, invPunishGain, sagGain);
            rightShaped = mono
                ? leftShaped
                : shapeChannel<YinActive, YangActive>(safeRightInput, 1, smoothed, invPunishGain, sagGain);
        };
        if (smoothed.yin > 0.0f) {
            if (smoothed.yang > 0.0f)
                shapeSample.template operator()<true, true>();
            else
                shapeSample.template operator()<true, false>();
        } else if (smoothed.yang > 0.0f) {
            shapeSample.template operator()<false, true>();
        } else {
            shapeSample.template operator()<false, false>();
        }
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
                tapeEnvelope = level + tapeAttackCoefficient * (tapeEnvelope - level);
            else
                tapeEnvelope = level + tapeReleaseCoefficient * (tapeEnvelope - level);
            tapeDamping = tapeAmount * kTapeDampingDepth * std::clamp((tapeEnvelope - kTapeDampingKnee) / kTapeDampingSpan, 0.0f, 1.0f);
        } else {
            tapeEnvelope = 0.0f;
        }
        const auto dampTape = [this, tapeDamping](float value, float& state) noexcept {
            state = value + tapeDampedCoefficient * (state - value);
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

} // namespace yinyeng
