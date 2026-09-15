#include "DSP/HarmonicEngine.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// Match the original 0.9995 pole at 48 kHz while preserving the same time
// response at every supported sample rate.
constexpr float kDcBlockTimeMs = 41.66f;

// Fast/slow envelope time constants used to make the harmonic density track
// program level rather than applying a fixed, level-independent gain.
constexpr float kEnvelopeAttackMs = 2.0f;
constexpr float kEnvelopeReleaseMs = 80.0f;

// YANG "valve" bias follower: slower than the density envelopes so it tracks
// the passage, not the transient, and a dedicated glide that keeps the bias
// moving inaudibly.
constexpr float kBiasFollowerAttackMs = 20.0f;
constexpr float kBiasFollowerReleaseMs = 180.0f;
constexpr float kBiasGlideMs = 25.0f;

// ADAA safety cutoff: below this step the divided difference is numerically
// meaningless, so the direct residual is used instead.
constexpr float kAdaaSafetyCutoff = 1.0e-6f;

// Antiderivatives of the polynomial residuals in the tanh drive domain.
// Odd residual 0.75 t^3 + 0.25 t^5 -> 0.1875 t^4 + t^6 / 24.
// Even residual 1.5 t^2 + 0.5 t^4 -> 0.5 t^3 + 0.1 t^5.
float adaaOddAntiderivative(float t) noexcept {
    const auto t2 = t * t;
    return 0.1875f * t2 * t2 + (t2 * t2 * t2) / 24.0f;
}

float adaaEvenAntiderivative(float t) noexcept {
    const auto t2 = t * t;
    return 0.5f * t2 * t + 0.1f * t2 * t2 * t;
}

// Thermal drift periods (seconds). Incommensurate so the combined wander
// does not repeat audibly; deterministic so identical renders stay
// bit-identical. Two-pi over period, scaled to 48 kHz, evaluated with the
// running sample index and advanced once per processed sample.
constexpr double kDriftOnePeriodSamples = 48000.0 * 7.3;
constexpr double kDriftTwoPeriodSamples = 48000.0 * 19.1;
constexpr float kDriftOneDepth = 0.035f;
constexpr float kDriftTwoDepth = 0.02f;

float onePoleCoefficient(double sampleRate, float timeMs) noexcept {
    const auto timeSeconds = std::max(timeMs, 0.001f) * 0.001f;
    return std::exp(-1.0f / (static_cast<float>(sampleRate) * timeSeconds));
}
}

void HarmonicEngine::prepare(double newSampleRate) noexcept {
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    dcBlockCoefficient = onePoleCoefficient(sampleRate, kDcBlockTimeMs);
    envelopeAttackCoefficient = onePoleCoefficient(sampleRate, kEnvelopeAttackMs);
    envelopeReleaseCoefficient = onePoleCoefficient(sampleRate, kEnvelopeReleaseMs);
    biasAttackCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerAttackMs);
    biasReleaseCoefficient = onePoleCoefficient(sampleRate, kBiasFollowerReleaseMs);
    biasGlideCoefficient = onePoleCoefficient(sampleRate, kBiasGlideMs);
    for (auto& stage : analogEvenStages)
        stage.prepare(sampleRate);
    reset();
}

void HarmonicEngine::reset() noexcept {
    for (auto& state : channels)
        state = ChannelState{};
    for (auto& stage : analogEvenStages)
        stage.reset();
    for (auto& adaa : adaaStates)
        adaa = AdaaPair{};
    driftSampleIndex = 0;
}

void HarmonicEngine::setMacros(float yin, float yang) noexcept {
    yinMacro = std::clamp(yin, 0.0f, 1.0f);
    yangMacro = std::clamp(yang, 0.0f, 1.0f);
}

void HarmonicEngine::setComponentTolerance(float factor) noexcept {
    analogEvenStages[1].setComponentTolerance(factor);
}

void HarmonicEngine::setAntialiasing(bool enable) noexcept {
    antialias = enable;
}

void HarmonicEngine::advanceDrift() noexcept {
    ++driftSampleIndex;
}

float HarmonicEngine::antialiasAdaa(AdaaState& state, float x1, float fallback,
                                    float (*antiderivative)(float)) noexcept {
    const auto x0 = state.lastInput;
    state.lastInput = x1;
    if (std::abs(x1 - x0) < kAdaaSafetyCutoff) {
        state.lastOutput = fallback;
        return fallback;
    }
    const auto value = (antiderivative(x1) - antiderivative(x0)) / (x1 - x0);
    if (!std::isfinite(value)) {
        state.lastOutput = fallback;
        return fallback;
    }
    state.lastOutput = value;
    return value;
}

float HarmonicEngine::process(float input, int channel) noexcept {
    channel = std::clamp(channel, 0, 1);
    advanceDrift();
    auto& state = channels[static_cast<std::size_t>(channel)];

    // Program-dependent drive: louder input drives the waveshaper harder,
    // matching how analog saturation stages become more harmonically rich as
    // level increases, while a fast/slow envelope keeps transients from being
    // over-driven relative to sustained material.
    const auto rectified = std::abs(input);
    const auto coefficient = rectified > state.envelope
        ? envelopeAttackCoefficient
        : envelopeReleaseCoefficient;
    state.envelope = coefficient * state.envelope + (1.0f - coefficient) * rectified;

    // Bounded drive keeps the waveshaper stable for any finite input,
    // including the extreme-magnitude safety test in DSPTests.cpp.
    // Each macro drives its own waveshaper. A shared drive term made YANG
    // rewrite the odd balance owned by YIN and vice versa, so the two controls
    // could not be used as independent tone choices.
    // Experimental personal-use candidate: reduce internal drive while keeping
    // polynomial balance and output trims fixed. Requires listening approval.
    constexpr float kDrivePerMacro = 1.0f;
    const auto oddDrive = 1.0f + kDrivePerMacro * yinMacro;
    const auto evenDrive = 1.0f + kDrivePerMacro * yangMacro;
    const auto xOdd = std::tanh(input * oddDrive);
    const auto xEven = std::tanh(input * evenDrive);
    const auto xOdd2 = xOdd * xOdd;
    const auto xEven2 = xEven * xEven;

    // Use odd residual powers without a linear term. Raw Chebyshev T3/T5
    // polynomials contain large +/-x terms; after the input tanh is driven,
    // those terms can cancel the dry fundamental at medium levels and make
    // perceived distortion decrease again as the input gets louder. Cubic
    // and quintic residuals keep the YIN path bounded and odd-symmetric while
    // making harmonic density track input level predictably.
    const auto odd3 = xOdd * xOdd2;
    const auto odd5 = odd3 * xOdd2;
    // Both even powers carry their second-harmonic term with the same sign and
    // vanish at x = 0, so the branch stays silent on digital silence and its
    // second harmonic keeps growing across the whole macro range. Mixing
    // Chebyshev T2 and T4 instead subtracted one x^2 term from the other and
    // made YANG collapse near the top of its travel.
    const auto even2 = 2.0f * xEven2;
    const auto even4 = 2.0f * xEven2 * xEven2;

    // Weight higher orders less so the character stays musical rather than
    // fizzy as the macro approaches 1.0, and scale by the program envelope so
    // quiet passages are not driven as hard as loud ones.
    const auto programWeight = 0.35f + 0.65f * std::min(state.envelope * 3.0f, 1.0f);
    // First-order antiderivative antialiasing of the analytic polynomial
    // residuals, evaluated in the tanh drive domain. The WDF circuit cascade
    // below keeps its direct evaluation path; only these band-limited terms
    // use ADAA, so the public even/odd contracts and the silence contract
    // are untouched. With antialiasing disabled the expressions reduce to
    // the exact previous direct evaluations.
    auto& adaa = adaaStates[static_cast<std::size_t>(channel)];
    const auto oddDirect = 0.75f * odd3 + 0.25f * odd5;
    const auto evenDirect = 0.75f * even2 + 0.25f * even4;
    auto oddResidual = oddDirect;
    auto evenResidual = evenDirect;
    if (antialias) {
        if (yinMacro > 0.0f)
            oddResidual = antialiasAdaa(adaa.odd, xOdd, oddDirect, adaaOddAntiderivative);
        else
            adaa.odd.lastInput = xOdd;
        if (yangMacro > 0.0f)
            evenResidual = antialiasAdaa(adaa.even, xEven, evenDirect, adaaEvenAntiderivative);
        else
            adaa.even.lastInput = xEven;
    }
    const auto oddDelta = yinMacro * programWeight * oddResidual;
    const auto polynomialEven = evenResidual;

    // ---- YANG circuit cascade ----
    // 1. A dedicated slow follower biases the "valve" operating point with
    //    the program level: quiet passages sit deeper in class-A conduction
    //    (thicker low-level body), loud passages glide toward cutoff (earlier
    //    compression). This is the signal-dependent operating point that real
    //    valve stages exhibit and the fixed polynomial lacked.
    const auto biasFollow = rectified > state.biasFollower
        ? biasAttackCoefficient
        : biasReleaseCoefficient;
    state.biasFollower = biasFollow * state.biasFollower
                       + (1.0f - biasFollow) * rectified;
    const auto targetBias = 0.6f * std::min(state.biasFollower, 1.0f);
    // Thermal operating-point wander, common to both channels: one hardware
    // unit shares its thermal state across its sides, so the drift is
    // common-mode and the per-channel difference stays owned by the
    // component-tolerance detune. Monotonic counter keeps renders
    // deterministic; both channels must advance exactly once per sample, so
    // the counter lives on the engine, not per-channel state.
    (void) channel;
    const auto index = static_cast<double>(driftSampleIndex);
    const auto drift = 1.0f
        + kDriftOneDepth * static_cast<float>(
            std::sin(2.0 * M_PI * index / kDriftOnePeriodSamples))
        + kDriftTwoDepth * static_cast<float>(
            std::sin(2.0 * M_PI * index / kDriftTwoPeriodSamples));
    state.yangBias = biasGlideCoefficient * state.yangBias
                   + (1.0f - biasGlideCoefficient) * (targetBias * drift);

    // 2. The WDF diode residual becomes the primary circuit signal, probed at
    //    the biased operating point. The two half-waves see slightly different
    //    drives, emulating the asymmetric conduction of a real stage; the
    //    residual is then projected onto its even part so the public
    //    YANG=even contract cannot be violated. Circuit evaluation happens
    //    once per sample: stage.process already runs both half-waves
    //    internally and returns their even projection.
    auto& stage = analogEvenStages[static_cast<std::size_t>(channel)];
    const auto circuitEven = yangMacro > 0.0f
        ? stage.process(std::tanh(input * (evenDrive + state.yangBias * (2.0f / 3.0f))))
        : 0.0f;

    // 3. Squaring the circuit residual yields a purely even rectification
    //    term - the transformer-density contribution: a parabolic knee that
    //    rises with conduction angle and thickens the low-level body.
    const auto circuitEnergy = circuitEven * circuitEven;
    const auto transformerDensity = circuitEnergy * (1.0f - 0.5f * circuitEnergy);

    constexpr float kCircuitBlend = 0.25f;
    // The previous even polynomial cancelled a large part of its own second
    // harmonic, so removing that cancellation left YANG much hotter than YIN
    // for the same macro value. Trim the whole even path so the two macros have
    // equal authority and the factory presets keep the balance they were tuned
    // for: the higher macro owns the harmonic character.
    constexpr float kEvenNormalisation = 0.187f;
    const auto evenDelta = yangMacro * programWeight * kEvenNormalisation
                         * ((1.0f - kCircuitBlend) * polynomialEven
                            + kCircuitBlend * (circuitEven + 0.8f * transformerDensity));

    // DC-block each path independently. Even-order content can still have a
    // non-zero program-dependent mean, despite being centered at x = 0.
    state.dcOdd = dcBlockCoefficient * state.dcOdd + (1.0f - dcBlockCoefficient) * oddDelta;
    state.dcEven = dcBlockCoefficient * state.dcEven + (1.0f - dcBlockCoefficient) * evenDelta;
    const auto blockedOdd = oddDelta - state.dcOdd;
    const auto blockedEven = evenDelta - state.dcEven;

    // Fixed makeup so the two macros feel comparable in level; presence gain
    // is applied later in the processor's mix stage, not here.
    constexpr float kResidualGain = 0.6f;
    return input + kResidualGain * (blockedOdd + blockedEven);
}

} // namespace yinyeng
