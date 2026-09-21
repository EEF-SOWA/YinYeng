#include "DSP/HarmonicEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

// ADAA-2 conditioning guards.
//
// The outer divided difference spans a turning point when the newest input
// returns close to the one two samples back. Answering that window with the
// direct residual is exactly where a saturation curve is flattest, so the
// alias leak is worst there. The updated eon_dsp core (Dsp/Adaa.h, pinned in
// third_party/eon_dsp) substitutes a centroid evaluation of the residual that
// keeps the linear term of the expansion, and guards the surviving quotient
// with a float-precision threshold scaled by the local magnitude. The same
// handling is used here, in the shaper drive domain.
//
// kAdaa2ZeroSpan is the numerical-zero test for the window. kAdaa2OutputBound
// still rejects a second-order estimate outside the residual range: the
// residuals are bounded (|r| <= 2 for |t| <= 1), so a larger value is
// numerical error by definition, not signal.
constexpr double kAdaa2ZeroSpan = 1.0e-9;
constexpr double kAdaa2OutputBound = 2.5;

// Antiderivatives of the polynomial residuals in the tanh drive domain,
// in double: the ADAA-2 three-point stencil amplifies rounding error.
// Odd residual 0.75 t^3 + 0.25 t^5 -> F1 = 0.1875 t^4 + t^6 / 24
//                                  -> F2 = 0.0375 t^5 + t^7 / 168.
// Even residual 1.5 t^2 + 0.5 t^4 -> F1 = 0.5 t^3 + 0.1 t^5
//                                 -> F2 = 0.125 t^4 + t^6 / 60.
double adaaOddFirstAntiderivative(double t) noexcept {
    const auto t2 = t * t;
    return 0.1875 * t2 * t2 + (t2 * t2 * t2) / 24.0;
}

double adaaOddSecondAntiderivative(double t) noexcept {
    const auto t2 = t * t;
    const auto t5 = t2 * t2 * t;
    return 0.0375 * t5 + t5 * t2 / 168.0;
}

double adaaEvenFirstAntiderivative(double t) noexcept {
    const auto t2 = t * t;
    return 0.5 * t2 * t + 0.1 * t2 * t2 * t;
}

double adaaEvenSecondAntiderivative(double t) noexcept {
    const auto t2 = t * t;
    return 0.125 * t2 * t2 + (t2 * t2 * t2) / 60.0;
}

// The residuals themselves, in double, used only for the centroid evaluation
// of the ADAA-2 degenerate window. These are d/dt of the first
// antiderivatives above, kept adjacent so the two views cannot drift apart.
double adaaOddResidual(double t) noexcept {
    const auto t2 = t * t;
    return 0.75 * t2 * t + 0.25 * t2 * t2 * t;
}

double adaaEvenResidual(double t) noexcept {
    const auto t2 = t * t;
    return 1.5 * t2 + 0.5 * t2 * t2;
}

// Antiderivative of tanh(t): ln cosh t, evaluated in the overflow-safe form
// |t| - ln 2 + log1p(e^-2|t|) so hot input gains cannot overflow cosh.
float adaaLogCosh(float t) noexcept {
    const auto a = std::abs(t);
    return a - 0.69314718055994531f + std::log1p(std::exp(-2.0f * a));
}

// Wave 3 grid-conduction bias memory. When a triode's grid is driven
// positive relative to the cathode it conducts, charging the coupling
// capacitor and shifting the stage's operating point negative; the charge
// then bleeds away slowly. Fast attack on positive grid excursions, slow
// release: the classic dynamic-bias mechanism of valve overdrive. Literature
// note: standard tube-amp theory (grid-leak biasing); not re-verified against
// a specific paper this session (web research blocked).
constexpr float kGridBiasAttackMs = 1.5f;
constexpr float kGridBiasReleaseMs = 140.0f;
constexpr float kGridBiasDepth = 0.30f;

// First physical network around the YANG WDF core. The coupling pole keeps
// the circuit from responding to an ideal DC source, the grid-charge memory
// compresses strong excursions like a driven valve input, and the plate/load
// pole limits the residual before it is blended with the polynomial path.
// These are deliberately conservative first-pass values; calibration against
// an authorised hardware/reference capture comes after the topology gate.
constexpr float kCircuitCouplingCutoffHz = 12.0f;
constexpr float kCircuitPlateLoadCutoffHz = 16000.0f;
constexpr float kCircuitGridAttackMs = 1.5f;
constexpr float kCircuitGridReleaseMs = 140.0f;
constexpr float kCircuitGridThreshold = 0.12f;
constexpr float kCircuitGridDepth = 0.24f;
// Push-pull triode stage: the even-biased saturation residual of the grid
// curve is projected onto its odd-symmetric part, so the stage contributes
// only odd harmonics and stays exactly silent at digital silence for any
// bias state.
constexpr float kTriodeSatDrive = 1.2f;
constexpr float kTriodeSatTrim = 0.55f;

// Antiderivative of the triode push-pull saturation residual
// r(x) = 1/2 [tanh(k(x+b)) - tanh(k(b-x))] with drive k. In terms of the
// internal tanh-domain argument t = k*x (bias b*k enters through the current
// bias argument), an antiderivative with respect to t is
// R(t) = 1/2 [ln cosh(t + c) + ln cosh(c - t)] / k where c = k*b is the
// current bias. ADAA divides the R difference by the x step, giving the
// divided difference of R in x directly.
constexpr float kTriodeAdaaDrive = kTriodeSatDrive;

inline float triodeLogCoshHalf(float t, float c) noexcept {
    // |t +- c| stays below ~3 for every supported input and bias, so the
    // plain log-cosh is numerically safe.
    const auto u = std::abs(t + c);
    const auto v = std::abs(c - t);
    return 0.5f * (std::log(std::cosh(u)) + std::log(std::cosh(v)));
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

float onePoleCutoffCoefficient(double sampleRate, float cutoffHz) noexcept {
    const auto safeCutoff = std::max(cutoffHz, 0.001f);
    return std::exp(-2.0f * static_cast<float>(M_PI) * safeCutoff
                    / static_cast<float>(sampleRate));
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
    gridAttackCoefficient = onePoleCoefficient(sampleRate, kGridBiasAttackMs);
    gridReleaseCoefficient = onePoleCoefficient(sampleRate, kGridBiasReleaseMs);
    circuitCouplingCoefficient = onePoleCutoffCoefficient(sampleRate,
                                                           kCircuitCouplingCutoffHz);
    circuitPlateLoadCoefficient = onePoleCutoffCoefficient(sampleRate,
                                                           kCircuitPlateLoadCutoffHz);
    circuitGridAttackCoefficient = onePoleCoefficient(sampleRate, kCircuitGridAttackMs);
    circuitGridReleaseCoefficient = onePoleCoefficient(sampleRate, kCircuitGridReleaseMs);
    analogEvenStage.prepare(sampleRate);
    reset();
}

void HarmonicEngine::reset() noexcept {
    state = ChannelState{};
    analogEvenStage.reset();
    adaa = AdaaPair{};
    driftSampleIndex = 0;
}

void HarmonicEngine::setMacros(float yin, float yang) noexcept {
    yinMacro = std::clamp(yin, 0.0f, 1.0f);
    yangMacro = std::clamp(yang, 0.0f, 1.0f);
}

void HarmonicEngine::setComponentTolerance(float factor) noexcept {
    analogEvenStage.setComponentTolerance(factor);
}

void HarmonicEngine::setAntialiasing(bool enable) noexcept {
    antialias = enable;
}

void HarmonicEngine::setAdaa2Enabled(bool enable) noexcept {
    adaa2Enabled = enable;
}

void HarmonicEngine::advanceDrift() noexcept {
    ++driftSampleIndex;
}

float HarmonicEngine::antialiasAdaa(AdaaState& state, float x1, float fallback,
                                    float (*antiderivative)(float)) noexcept {
    const auto x0 = state.lastInput;
    state.lastInput = x1;
    if (std::abs(x1 - x0) < kAdaaSafetyCutoff)
        return fallback;
    const auto value = (antiderivative(x1) - antiderivative(x0)) / (x1 - x0);
    return std::isfinite(value) ? value : fallback;
}

float HarmonicEngine::antialiasResidual(Adaa2State& state, float x2f, float fallback,
                                        double (*residual)(double),
                                        double (*firstAntiderivative)(double),
                                        double (*secondAntiderivative)(double)) noexcept {
    const auto x2 = static_cast<double>(x2f);
    const auto x1 = state.x1;
    const auto x0 = state.x0;
    state.x0 = x1;
    state.x1 = x2;

    const auto step = x2 - x1;   // newest interval
    const auto inner = x1 - x0;  // previous interval
    const auto span = x2 - x0;   // outer span of the three-sample window

    // The ADAA-1 interval average is the first-order result and the fallback
    // for every ill-conditioned second-order estimate. It is meaningless
    // once the newest step collapses.
    const auto hasAdaa1 = std::abs(step) >= kAdaaSafetyCutoff;
    const auto adaa1 = hasAdaa1
        ? (firstAntiderivative(x2) - firstAntiderivative(x1)) / step
        : 0.0;

    if (std::abs(span) < kAdaa2ZeroSpan) {
        // The window collapsed: a turning point crossed inside one interval,
        // or a held sample. The direct residual is the alias source here, so
        // use the centroid forms from the updated eon_dsp core instead. The
        // centroid keeps the linear term of the expansion; the surviving
        // quotient is only trusted above the float-precision threshold.
        auto centroid = [residual](double point) noexcept {
            return static_cast<float>(residual(point));
        };
        auto value = fallback;
        if (std::abs(inner) < kAdaa2ZeroSpan) {
            value = centroid((x0 + x1 + x2) / 3.0);
        } else {
            const auto a = x2;
            const auto b = x1;
            const auto da = a - b;
            const auto scale = std::max(1.0, std::max(std::abs(a), std::abs(b)));
            const auto middleEps = std::sqrt(std::numeric_limits<float>::epsilon()) * scale;
            value = centroid(a + (b - a) / 3.0);
            if (adaa2Enabled && std::abs(da) > middleEps) {
                const auto quotient = 2.0 * (firstAntiderivative(a) * da
                                           - secondAntiderivative(a)
                                           + secondAntiderivative(b)) / (da * da);
                if (std::isfinite(quotient) && std::abs(quotient) <= kAdaa2OutputBound)
                    value = static_cast<float>(quotient);
            }
        }
        return std::isfinite(value) ? value : fallback;
    }

    if (!adaa2Enabled) {
        if (hasAdaa1 && std::isfinite(adaa1))
            return static_cast<float>(adaa1);
        return fallback;
    }

    // Well-conditioned window: the second-order three-point divided
    // difference, with a midpoint substitution for either inner interval
    // that has itself collapsed.
    const auto forward = std::abs(step) < kAdaa2ZeroSpan
        ? firstAntiderivative(0.5 * (x1 + x2))
        : (secondAntiderivative(x2) - secondAntiderivative(x1)) / step;
    const auto backward = std::abs(inner) < kAdaa2ZeroSpan
        ? firstAntiderivative(0.5 * (x0 + x1))
        : (secondAntiderivative(x1) - secondAntiderivative(x0)) / inner;
    const auto candidate = 2.0 * (forward - backward) / span;
    if (std::isfinite(candidate) && std::abs(candidate) <= kAdaa2OutputBound)
        return static_cast<float>(candidate);

    if (hasAdaa1 && std::isfinite(adaa1))
        return static_cast<float>(adaa1);
    return fallback;
}

float HarmonicEngine::process(float input) noexcept {
    advanceDrift();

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

    // The drive tanh is itself a nonlinearity: evaluated directly it folds
    // harmonics exactly like the residuals it feeds. ADAA-1 in the drive
    // domain t = k*x (antiderivative ln cosh t) interval-averages it, which
    // measurably lowers the folded floor under every downstream stage.
    // When antialiasing is off the states still track the drive argument so
    // re-enabling never starts from stale history.
    const auto driveTanh = [this](float t, AdaaState& adaaState, bool enabled) noexcept {
        const auto direct = std::tanh(t);
        if (!enabled) {
            adaaState.lastInput = t;
            return direct;
        }
        return antialiasAdaa(adaaState, t, direct, adaaLogCosh);
    };
    const auto tOdd = input * oddDrive;
    const auto tEven = input * evenDrive;
    const auto xOdd = driveTanh(tOdd, adaa.driveOdd, antialias);
    const auto xEven = driveTanh(tEven, adaa.driveEven, antialias);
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
    // Antiderivative antialiasing of the analytic polynomial residuals,
    // evaluated in the tanh drive domain. The WDF circuit cascade below
    // keeps its direct evaluation path; only these band-limited terms use
    // ADAA, so the public even/odd contracts and the silence contract are
    // untouched. With antialiasing disabled the expressions reduce to the
    // exact previous direct evaluations.
    const auto oddDirect = 0.75f * odd3 + 0.25f * odd5;
    const auto evenDirect = 0.75f * even2 + 0.25f * even4;
    auto oddResidual = oddDirect;
    auto evenResidual = evenDirect;
    if (antialias) {
        if (yinMacro > 0.0f) {
            oddResidual = antialiasResidual(adaa.odd, xOdd, oddDirect,
                                            adaaOddResidual,
                                            adaaOddFirstAntiderivative,
                                            adaaOddSecondAntiderivative);
        } else {
            adaa.odd.x0 = adaa.odd.x1;
            adaa.odd.x1 = xOdd;
        }
        if (yangMacro > 0.0f) {
            evenResidual = antialiasResidual(adaa.even, xEven, evenDirect,
                                             adaaEvenResidual,
                                             adaaEvenFirstAntiderivative,
                                             adaaEvenSecondAntiderivative);
        } else {
            adaa.even.x0 = adaa.even.x1;
            adaa.even.x1 = xEven;
        }
    } else {
        // Keep the residual input history current so re-enabling
        // antialiasing never divides across the disabled span.
        adaa.odd.x0 = adaa.odd.x1;
        adaa.odd.x1 = xOdd;
        adaa.even.x0 = adaa.even.x1;
        adaa.even.x1 = xEven;
    }
    // ---- Wave 3 push-pull triode grid-conduction stage ----
    // Strong grid excursions charge the bias memory fast; the charge bleeds
    // away slowly, shifting the effective operating point like the coupling
    // capacitor of a real triode stage. The memory follows the rectified
    // program magnitude, not the raw waveform: its ripple then sits at twice
    // the tone frequency, so amplitude modulation of the odd residual lands
    // back on odd harmonics only and the public YIN=odd contract survives by
    // construction (a one-sided driver would ripple at f0 and create even
    // sidebands). Digital silence keeps the memory at exactly zero.
    const auto gridCoefficient = rectified > state.gridBias
        ? gridAttackCoefficient
        : gridReleaseCoefficient;
    state.gridBias = gridCoefficient * state.gridBias
                   + (1.0f - gridCoefficient) * rectified;
    if (!std::isfinite(state.gridBias))
        state.gridBias = 0.0f;
    const auto triodeBias = kGridBiasDepth * std::min(state.gridBias, 2.0f);

    // Push-pull odd projection of a biased soft-saturation curve:
    // r(x) = 1/2 [F(x+b) - F(b-x)] is structurally odd-symmetric and exactly
    // zero at x = 0 for any bias b, so the public silence and odd-family
    // contracts hold by construction, not by trimming. The bias also lowers
    // the small-signal gain F'(b), giving program-dependent compression.
    const auto triodeSat = [](float v) noexcept {
        return std::tanh(v * kTriodeSatDrive);
    };
    // The stage is driven by the YIN branch's own band-limited drive signal
    // xOdd, so its bias ripple cannot amplitude-modulate the YANG even path
    // (a real push-pull pair shares the grid bias memory but separate plates
    // see separate signals - the public macro contracts follow the same
    // separation).
    const auto triodeIn = xOdd;
    const auto triodeDirect = 0.5f * (triodeSat(triodeIn + triodeBias)
                                    - triodeSat(triodeBias - triodeIn));
    // ADAA-1 for the biased triode residual, evaluated in the drive domain
    // t = k*xOdd with the current bias c = k*triodeBias. Falls back to the
    // direct residual for tiny steps exactly like the polynomial paths.
    const auto triodeDrive = kTriodeAdaaDrive;
    const auto biasShift = triodeDrive * triodeBias;
    float triodeResidual = triodeDirect;
    if (antialias && yinMacro > 0.0f) {
        // Inlined ADAA-1 (same safety rules as antialiasAdaa): the
        // antiderivative depends on the per-sample bias argument. A
        // near-zero division step falls back to the direct residual, and the
        // stale ADAA state is never accepted back into a silent tail.
        const auto x1 = triodeIn;
        const auto x0 = adaa.triode.lastInput;
        const auto step = x1 - x0;
        if (std::abs(step) > kAdaaSafetyCutoff) {
            const auto value = (triodeLogCoshHalf(triodeDrive * x1, biasShift)
                              - triodeLogCoshHalf(triodeDrive * x0, biasShift))
                             / (kTriodeAdaaDrive * step);
            if (std::isfinite(value)) {
                triodeResidual = value;
                adaa.triode.lastInput = x1;
            }
        } else {
            adaa.triode.lastInput = x1;
        }
    } else {
        adaa.triode.lastInput = triodeIn;
    }
    const auto triodeDelta = yinMacro * programWeight * kTriodeSatTrim
                           * triodeResidual;

    const auto oddDelta = yinMacro * programWeight * oddResidual + triodeDelta;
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
    // unit shares its thermal state across its sides. Each channel's engine
    // owns its counter, but the processor advances every engine exactly once
    // per sample from the same reset point, so the drift stays common-mode
    // and the per-channel difference stays owned by the component-tolerance
    // detune.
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
    auto& stage = analogEvenStage;
    // The WDF circuit's tanh drive gets the same interval-averaged treatment:
    // the diode solver has no analytic antiderivative of its own, so the
    // cleanest alias reduction available is an antialiased drive signal.
    const auto tCircuit = input * (evenDrive + state.yangBias * (2.0f / 3.0f));
    const auto circuitDrive = driveTanh(tCircuit, adaa.driveCircuit, antialias);

    // Coupling capacitor: remove the slowly varying operating-point component
    // before the nonlinear circuit. This is a one-pole companion to a series
    // coupling capacitor and high-value grid leak; it is advanced once per
    // sample so the subsequent positive/negative even probe sees one shared
    // circuit state rather than two competing histories.
    state.circuitCoupling = circuitCouplingCoefficient * state.circuitCoupling
                          + (1.0f - circuitCouplingCoefficient) * circuitDrive;
    if (!std::isfinite(state.circuitCoupling))
        state.circuitCoupling = 0.0f;
    const auto coupledCircuitDrive = circuitDrive - state.circuitCoupling;

    // Grid-charge capacitor: rectified excess drive charges quickly and
    // discharges slowly. The symmetric magnitude envelope keeps the public
    // YANG-even contract intact while adding a real state-dependent knee.
    const auto gridExcursion = std::max(std::abs(coupledCircuitDrive)
                                            - kCircuitGridThreshold,
                                        0.0f);
    const auto circuitGridFollow = gridExcursion > state.circuitGridCharge
        ? circuitGridAttackCoefficient
        : circuitGridReleaseCoefficient;
    state.circuitGridCharge = circuitGridFollow * state.circuitGridCharge
                            + (1.0f - circuitGridFollow) * gridExcursion;
    if (!std::isfinite(state.circuitGridCharge))
        state.circuitGridCharge = 0.0f;
    const auto circuitGridGain = 1.0f
                               - kCircuitGridDepth
                                   * std::min(state.circuitGridCharge, 1.0f);
    const auto biasedCircuitDrive = coupledCircuitDrive * circuitGridGain;
    const auto circuitEven = yangMacro > 0.0f
        ? stage.process(biasedCircuitDrive)
        : 0.0f;

    // Plate/load pole: the nonlinear residual is not allowed to retain
    // unlimited ultrasonic energy before the transformer-density contribution.
    // This is intentionally separate from the processor's final bandwidth
    // safety pole, so it models the circuit probe rather than the output cap.
    state.circuitPlateLoad = circuitPlateLoadCoefficient * state.circuitPlateLoad
                           + (1.0f - circuitPlateLoadCoefficient) * circuitEven;
    if (!std::isfinite(state.circuitPlateLoad))
        state.circuitPlateLoad = 0.0f;
    const auto loadedCircuitEven = state.circuitPlateLoad;

    // 3. Squaring the circuit residual yields a purely even rectification
    //    term - the transformer-density contribution: a parabolic knee that
    //    rises with conduction angle and thickens the low-level body.
    const auto circuitEnergy = loadedCircuitEven * loadedCircuitEven;
    const auto transformerDensity = circuitEnergy * (1.0f - 0.5f * circuitEnergy);

    // The WDF branch supplies the stateful valve character. Its gradual
    // diode knee produces fewer high-drive intermodulation sidebands than
    // the polynomial residual, while the analytic path keeps the macro's
    // core even-harmonic response stable.
    // YANG circuit blend: how much of the even residual comes from the WDF
    // circuit cascade rather than the analytic polynomial. Overridable at build
    // time (YINYENG_CIRCUIT_BLEND) so a tuning sweep does not need a source
    // edit; the shipped value stays the default.
#ifndef YINYENG_CIRCUIT_BLEND
#define YINYENG_CIRCUIT_BLEND 0.35f
#endif
    constexpr float kCircuitBlend = YINYENG_CIRCUIT_BLEND;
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
