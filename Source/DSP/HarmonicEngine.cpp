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
// Below this tanh-domain step the interval mean has a closed series form that
// needs no antiderivative or division; its truncation error stays under -120 dB.
constexpr float kTanhSeriesMaxSpan = 0.125f;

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

// Antiderivatives of the even polynomial residual in the tanh drive domain,
// in double: the ADAA-2 three-point stencil amplifies rounding error.
// Even residual kEvenPoly (1.5 t^2 + 0.5 t^4) + kEvenUpper u(t)
//   -> F1 = kEvenPoly (0.5 t^3 + 0.1 t^5) + kEvenUpper U1(t)
//   -> F2 = kEvenPoly (0.125 t^4 + t^6 / 60) + kEvenUpper U2(t).
// The polynomial alone left YANG with almost no upper series (H4 45 dB, H6 52 dB under H2 at macro 1,
// -18 dBFS): its t^4 term falls with amplitude^2. The soft full-wave rectifier u carries the |sin|
// series (H4 -14, H6 -21 dB re H2) above its knee and is quadratic below it, so the knee sets how
// far down in level the upper series reaches. A fixed 0.08 knee kept quiet passages clean but left
// H14/H16 at -92/-95 dBc at macro 1, -18 dBFS; a fixed 0.02 knee lifted them to -74/-77 but put quiet
// H2 (macro 0.5, -36 dBFS) 8 dB higher, flattening the level law. So the knee follows the program:
// the residual crossfades from the 0.08 form to the 0.02 form by w from the program envelope.
// ADAA is linear in the residual, so each form keeps its own fixed-curve ADAA history and w only
// mixes their outputs; a knee that moved inside one ADAA history would divide antiderivatives
// of two different curves. Below 0.02 the series stops growing (|t| falls as 1/k^2). A smaller
// polynomial share cost a hot 55 Hz bass note its H2 (testBassNotesCarryTheirLowHarmonics).
constexpr double kEvenUpper = 0.25;
constexpr double kEvenPoly = 0.7;
constexpr double kEvenKnee = 0.08;
constexpr double kEvenKneeHot = 0.02;
// Program envelope where the hot knee starts and is fully in: -33 and -21 dBFS (it reads under a sine peak).
constexpr float kHotKneeStart = 0.0224f;
constexpr float kHotKneeFull = 0.0891f;

// Soft full-wave rectifier sqrt(t^2 + e^2) - e: even, zero at t = 0, |u| < 1 on [-1, 1].
double evenUpper(double t, double e) noexcept {
    return std::sqrt(t * t + e * e) - e;
}

// The first and second antiderivative at one point, evaluated together.
struct AntiderivativePair {
    double first;
    double second;
};

AntiderivativePair evenUpperAntiderivatives(double t, double e) noexcept {
    const auto root = std::sqrt(t * t + e * e);
    const auto area = std::asinh(t / e);
    return {0.5 * (t * root + e * e * area) - e * t,
            0.5 * (root * root * root / 3.0 + e * e * (t * area - root)) - 0.5 * e * t * t};
}

AntiderivativePair adaaEvenAntiderivatives(double t) noexcept {
    const auto t2 = t * t;
    const auto upper = evenUpperAntiderivatives(t, kEvenKnee);
    return {kEvenPoly * (0.5 * t2 * t + 0.1 * t2 * t2 * t) + kEvenUpper * upper.first,
            kEvenPoly * (0.125 * t2 * t2 + (t2 * t2 * t2) / 60.0) + kEvenUpper * upper.second};
}

// OddOrderShaper's arctan curve S = atan(g t) / g for the YIN residual, with its
// first two antiderivatives for ADAA-2, in double like the even forms below.
// The direct curve takes g explicitly; the ADAA-2 path evaluates the g = 1 forms on u = g t.
// shortcut: mirrors OddOrderShaper.cpp's curve and law by hand; expose them from OddOrderShaper.h if they move again.
constexpr float kOddRestCurvature = 1.5707964f;

double oddShape(double t, double g) noexcept {
    return std::atan(g * t) / g;
}

// F2 = P(g t) / (2 g^3) with P(u) = (u^2 - 1) atan u + u - u ln(1 + u^2). P's leading terms cancel to
// u^3 / 3, which the ADAA-2 stencil would amplify, so small u takes the series of P (error under 1e-14).
double oddShapeSecondSeries(double u, double u2) noexcept {
    return u * u2 * (1.0 / 3.0 + u2 * (-1.0 / 30.0 + u2 * (1.0 / 105.0 + u2 * (-1.0 / 252.0
                + u2 * (1.0 / 495.0 - u2 / 858.0)))));
}

double oddShapeSecond(double t, double g) noexcept {
    const auto u = g * t;
    const auto u2 = u * u;
    const auto core = std::abs(u) < 0.1
        ? oddShapeSecondSeries(u, u2)
        : (u2 - 1.0) * std::atan(u) + u - u * std::log1p(u2);
    return core / (2.0 * g * g * g);
}

// F1 = (t atan u - ln(1 + u^2) / (2 g)) / g together with F2, sharing atan u and ln(1 + u^2).
AntiderivativePair oddShapeAntiderivatives(double t, double g) noexcept {
    const auto u = g * t;
    const auto u2 = u * u;
    const auto angle = std::atan(u);
    const auto logTerm = std::log1p(u2);
    const auto core = std::abs(u) < 0.1
        ? oddShapeSecondSeries(u, u2)
        : (u2 - 1.0) * angle + u - u * logTerm;
    return {(t * angle - logTerm / (2.0 * g)) / g, core / (2.0 * g * g * g)};
}

// The residuals themselves, in double, used only for the centroid evaluation
// of the ADAA-2 degenerate window. These are d/dt of the first
// antiderivatives above, kept adjacent so the two views cannot drift apart.
double adaaEvenResidual(double t) noexcept {
    const auto t2 = t * t;
    return kEvenPoly * (1.5 * t2 + 0.5 * t2 * t2) + kEvenUpper * evenUpper(t, kEvenKnee);
}

// The same even residual with the hot knee, and its antiderivatives.
double evenHotResidual(double t) noexcept {
    const auto t2 = t * t;
    return kEvenPoly * (1.5 * t2 + 0.5 * t2 * t2) + kEvenUpper * evenUpper(t, kEvenKneeHot);
}

AntiderivativePair evenHotAntiderivatives(double t) noexcept {
    const auto t2 = t * t;
    const auto upper = evenUpperAntiderivatives(t, kEvenKneeHot);
    return {kEvenPoly * (0.5 * t2 * t + 0.1 * t2 * t2 * t) + kEvenUpper * upper.first,
            kEvenPoly * (0.125 * t2 * t2 + (t2 * t2 * t2) / 60.0) + kEvenUpper * upper.second};
}

// Antiderivative of tanh(t): ln cosh t, evaluated in the overflow-safe form
// |t| - ln 2 + log1p(e^-2|t|) so hot input gains cannot overflow cosh. In
// double: ADAA divides its difference by steps down to 1e-6, and float
// rounding of F there produced single-sample spikes up to -40 dBFS.
double adaaLogCosh(double t) noexcept {
    const auto a = std::abs(t);
    return a - 0.69314718055994531 + std::log1p(std::exp(-2.0 * a));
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
// Trim on the biased push-pull triode residual. Exposed as a build knob so the
// stage can be isolated: 0 leaves only the analytic polynomial residual, which
// is how the level-dependent reversal below was traced. The shipped value is
// the original 0.55 and the knob is a diagnostic, not a voicing control.
#ifndef YINYENG_TRIODE_TRIM
#define YINYENG_TRIODE_TRIM 0.55
#endif
constexpr float kTriodeSatTrim = static_cast<float>(YINYENG_TRIODE_TRIM);

// Fundamental compensation for the YIN branch. The odd shaper residual
// t - atan(g t)/g carries a fundamental of (r - 1)/(r + 1) t per unit drive,
// r = sqrt(1 + (g A)^2), exactly for a sine of peak A, and the biased
// push-pull triode passes a near-unity fundamental with describing-function
// gain g(A, b) = sech^2(k b) * (1.2 + A^2(-0.405 + 1.24 b^2)
// + A^4(0.114 - 0.53 b^2)), fit error <= 0.5%. Together they made the yin
// macro a loudness control: measured H1 rose 3.87 dB from yin 0.25 to 1.0 at
// fixed +12 dB input (docs/validation/2026-09-22-uad-reference). The
// compensation subtracts the estimated fundamental on a lag-matched pure-tone
// basis derived from peak followers on the input and the post-ADAA drive
// signal, so it removes loudness coupling without adding harmonics of its
// own and without phase mismatch against the residual's fundamental at high
// frequency. 0 restores the previous behaviour exactly.
#ifndef YINYENG_FUND_COMP
#define YINYENG_FUND_COMP 1.0f
#endif
constexpr float kFundComp = std::clamp(static_cast<float>(YINYENG_FUND_COMP),
                                       0.0f, 1.0f);

// Calibration scale on the triode compensation estimate, tuned against the
// SETTLED level-neutral sweep, the odd-density slope and the macro
// monotonicity probe. 0.95 measures ~0.12 dB of settled yin-macro H1 spread
// (contract <1.5 dB, plan target <0.5 dB) once the compensation envelopes
// are fully warm (~1 s in; shorter windows measure the warmup and mislead
// the tuning), keeps the +12/+24 dB density slope above its 13 dB floor,
// and keeps the amp-0.8 H3/H1 growth curve monotone. The shaper term skips
// it: its describing function is exact, and 0.95 there left 5% of a
// drive-proportional fundamental in, a 1.97 dB settled H1 spread.
#ifndef YINYENG_COMP_SCALE
#define YINYENG_COMP_SCALE 0.95f
#endif
constexpr float kFundCompScale = static_cast<float>(YINYENG_COMP_SCALE);

// Calibration tracker for the analytic fundamental predictor below. Far
// slower than an attack transient (~5 ms) so the fast estimate keeps leading
// rising edges, fast enough to settle inside the steady-state measurement
// warmups the contracts use (~170 ms at 48 kHz).
constexpr float kFundCompCalMs = 150.0f;
// The peak follower's release is a sawtooth between peaks; on the compensation it became sidebands of the fundamental.
// Short on purpose: its slower ripple gives low notes part of YIN's H3, which 10 ms cut by 15 dB at 55 Hz.
constexpr float kPeakSmoothMs = 0.3f;
// Bounds on the tracked measured/analytic ratio. The upper clamp keeps the
// analytic term strictly a fallback — where the measured envelope reads
// higher than the sine model (clipped xOdd carries harmonics, so its RMS
// exceeds the fundamental) the measurement always wins. The lower clamp
// bounds the analytic contribution where the true drive-path gain falls
// below the model beyond the tracker's reach (far above the audible band
// the subtraction basis attenuates anyway).
constexpr float kFundCompCalMin = 0.35f;
constexpr float kFundCompCalMax = 1.0f;

// Exponent on the high-level compensation taper: taperArg^p. ~1.1 keeps
// enough compensation at hot levels to pin the fundamental (the
// monotonicity gate) while the 0.95 scale keeps low-level spread tight.
#ifndef YINYENG_COMP_TAPER
#define YINYENG_COMP_TAPER 1.1f
#endif

// Fixed derate on the analytic predictor, folding the sine model's fit error
// and the RMS-over-fundamental bias of the measured reference to one side so
// the analytic term never leads at steady state. It is deliberately stronger
// than 1/kFundCompScale: the measured envelope reads a few percent over the
// pure fundamental once xOdd carries harmonics, and the analytic predictor
// must stay the fast lower bound rather than the steady-state winner.
constexpr float kAnalyticDerate = 0.80f;

// Analytic describing function of the drive tanh: the fundamental amplitude
// of tanh(u * sin θ), fit as a saturating rational with the correct limits
// (D ~ u for small u, D -> 4/π at saturation). Max abs error 0.015 over
// u ∈ [0, 50]. u is clamped so extreme inputs cannot overflow the quadratic
// denominator; the curve is already saturated there.
[[maybe_unused]] float tanhDriveFundamental(float u) noexcept {
    u = std::clamp(u, 0.0f, 8.0f);
    return u * (1.0f + 0.8784f * u)
             / (1.0f + 0.6169f * u + 0.6912f * u * u);
}

// Odd residual topology. 0 is the shipped arctan shaper on the linear drive. 1
// is the older experiment against the retired tanh -> polynomial order's H3
// null: tanh(0.75 s^3 + 0.25 s^5) on the raw drive. The composite has no closed-form antiderivative, so
// topology 1 uses direct evaluation and relies on oversampling for
// antialiasing; it is an experimental variant, not the shipped default.
#ifndef YINYENG_ODD_TOPOLOGY
#define YINYENG_ODD_TOPOLOGY 0
#endif

// Antiderivative of the triode push-pull saturation residual
// r(x) = 1/2 [tanh(k(x+b)) - tanh(k(b-x))] with drive k. In terms of the
// internal tanh-domain argument t = k*x (bias b*k enters through the current
// bias argument), an antiderivative with respect to t is
// R(t) = 1/2 [ln cosh(t + c) + ln cosh(c - t)] / k where c = k*b is the
// current bias. ADAA divides the R difference by the x step, giving the
// divided difference of R in x directly.
constexpr float kTriodeAdaaDrive = kTriodeSatDrive;

inline double triodeLogCoshHalf(double t, double c) noexcept {
    // |t +- c| stays below ~3 for every supported input and bias, so the
    // plain log-cosh is numerically safe; double for the same reason as
    // adaaLogCosh.
    const auto u = std::abs(t + c);
    const auto v = std::abs(c - t);
    return 0.5 * (std::log(std::cosh(u)) + std::log(std::cosh(v)));
}

// Thermal drift periods (seconds). Incommensurate so the combined wander
// does not repeat audibly; deterministic so identical renders stay
// bit-identical. Kept in seconds and converted with the actual processing
// rate: the drift is a physical warm-up, so an oversampled quality path must
// not run it 4-8x faster than the host hears it.
constexpr double kDriftOnePeriodSeconds = 7.3;
constexpr double kDriftTwoPeriodSeconds = 19.1;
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
    oddFundCalCoefficient = onePoleCoefficient(sampleRate, kFundCompCalMs);
    peakSmoothCoefficient = onePoleCoefficient(sampleRate, kPeakSmoothMs);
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
    driftOverrideIndex = 0;
    driftOverrideValue = 1.0f;
    linkedEnvelopeMagnitude = -1.0f;
    evenResidualGain = 1.0f;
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

float HarmonicEngine::evaluateDrift(std::uint64_t index, double processingSampleRate) noexcept {
    const auto rate = std::isfinite(processingSampleRate) && processingSampleRate > 0.0
        ? processingSampleRate
        : 48000.0;
    const auto seconds = static_cast<double>(index) / rate;
    return 1.0f
        + kDriftOneDepth * static_cast<float>(
            std::sin(2.0 * M_PI * seconds / kDriftOnePeriodSeconds))
        + kDriftTwoDepth * static_cast<float>(
            std::sin(2.0 * M_PI * seconds / kDriftTwoPeriodSeconds));
}

template <typename Fallback, typename Antiderivative>
float HarmonicEngine::antialiasAdaa(AdaaState& state, float x1, Fallback fallback,
                                    Antiderivative antiderivative) noexcept {
    const auto x0 = state.lastInput;
    state.lastInput = x1;
    const auto span = x1 - x0;
    if (std::abs(span) < kTanhSeriesMaxSpan) {
        state.antiderivativeValid = false;
        return tanhIntervalMean(0.5f * (x0 + x1), span);
    }
    const auto f0 = state.antiderivativeValid
        ? state.lastAntiderivative
        : antiderivative(static_cast<double>(x0));
    const auto f1 = antiderivative(static_cast<double>(x1));
    state.lastAntiderivative = f1;
    state.antiderivativeValid = true;
    const auto value = (f1 - f0) / (static_cast<double>(x1) - static_cast<double>(x0));
    return static_cast<float>(value);
}

template <typename Fallback, typename Residual, typename Antiderivatives, typename Second>
float HarmonicEngine::antialiasResidual(Adaa2State& state, float x2f, Fallback fallback,
                                        Residual residual,
                                        Antiderivatives antiderivatives,
                                        Second secondAntiderivative) noexcept {
    const auto x2 = static_cast<double>(x2f);
    const auto x1 = state.x1;
    const auto x0 = state.x0;
    state.x0 = x1;
    state.x1 = x2;

    const auto step = x2 - x1;   // newest interval
    const auto inner = x1 - x0;  // previous interval
    const auto span = x2 - x0;   // outer span of the three-sample window

    // The divided differences need F2 alone; F1 feeds only ADAA-1 and the rare fallbacks, so it is evaluated on demand.
    const auto hasAdaa1 = std::abs(step) >= kAdaaSafetyCutoff;
    const auto adaa1 = [&] { return (antiderivatives(x2).first - antiderivatives(x1).first) / step; };

    if (std::abs(span) < kAdaa2ZeroSpan) {
        state.antiderivativesValid = false;
        // The window collapsed: a turning point crossed inside one interval,
        // or a held sample. The direct residual is the alias source here, so
        // use the centroid forms from the updated eon_dsp core instead. The
        // centroid keeps the linear term of the expansion; the surviving
        // quotient is only trusted above the float-precision threshold.
        auto centroid = [residual](double point) noexcept {
            return static_cast<float>(residual(point));
        };
        float value;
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
                const auto newest = antiderivatives(a);
                const auto quotient = 2.0 * (newest.first * da
                                           - newest.second
                                           + secondAntiderivative(b)) / (da * da);
                if (std::abs(quotient) <= kAdaa2OutputBound)
                    value = static_cast<float>(quotient);
            }
        }
        return std::isfinite(value) ? value : fallback();
    }

    if (!adaa2Enabled) {
        state.antiderivativesValid = false;
        if (hasAdaa1) {
            const auto value = adaa1();
            if (std::isfinite(value))
                return static_cast<float>(value);
        }
        return fallback();
    }

    // Well-conditioned window: the second-order three-point divided
    // difference, with a midpoint substitution for either inner interval
    // that has itself collapsed.
    const auto f2x2 = secondAntiderivative(x2);
    const auto f2x1 = state.antiderivativesValid
        ? state.f2x1
        : secondAntiderivative(x1);
    const auto f2x0 = state.antiderivativesValid
        ? state.f2x0
        : secondAntiderivative(x0);
    const auto stepTiny = std::abs(step) < kAdaa2ZeroSpan;
    const auto innerTiny = std::abs(inner) < kAdaa2ZeroSpan;
    double candidate = 0.0;
    if (!stepTiny && !innerTiny) {
        // One division instead of three: (df/step - db/inner) / span.
        const auto deltaForward = f2x2 - f2x1;
        const auto deltaBackward = f2x1 - f2x0;
        candidate = 2.0 * (deltaForward * inner - deltaBackward * step)
                  / (step * inner * span);
    } else {
        const auto forward = stepTiny
            ? antiderivatives(0.5 * (x1 + x2)).first
            : (f2x2 - f2x1) / step;
        const auto backward = innerTiny
            ? antiderivatives(0.5 * (x0 + x1)).first
            : (f2x1 - f2x0) / inner;
        candidate = 2.0 * (forward - backward) / span;
    }
    // Keep the newest endpoint's antiderivatives for the next sample: its
    // x1/x0 history is exactly the pair this call just advanced.
    state.f2x0 = f2x1;
    state.f2x1 = f2x2;
    state.antiderivativesValid = true;
    if (std::abs(candidate) <= kAdaa2OutputBound)
        return static_cast<float>(candidate);

    if (hasAdaa1)
        return static_cast<float>(adaa1());
    return fallback();
}

namespace {
// Direct engine callers get the same bounded-input contract as the processor:
// finite extremes are clamped below the float overflow range and non-finite
// samples become digital silence.
float sanitizedEngineInput(float input) noexcept {
    constexpr float kMax = 256.0f;
    return std::abs(input) <= kMax
        ? input
        : (std::isfinite(input) ? std::copysign(kMax, input) : 0.0f);
}
} // namespace

float HarmonicEngine::process(float input, float evenInput) noexcept {
    input = sanitizedEngineInput(input);
    evenInput = sanitizedEngineInput(evenInput);
    advanceDrift();

    // Program-dependent drive: louder input drives the waveshaper harder,
    // matching how analog saturation stages become more harmonically rich as
    // level increases, while a fast/slow envelope keeps transients from being
    // over-driven relative to sustained material.
    //
    // The processor supplies one shared magnitude for both channels so the
    // pair keeps a single harmonic density; a negative value means this engine
    // tracks its own input (standalone use, where there is no stereo partner).
    const auto rectified = linkedEnvelopeMagnitude >= 0.0f
        ? linkedEnvelopeMagnitude
        : std::abs(input);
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

    // Level-tracking harmonic density. The clamped weight this replaces
    // saturated at an envelope of 1/3, roughly +13.5 dB into the nominal
    // -18 dBFS reference tone. Past that point the residual stopped growing
    // while the dry signal kept rising, so the measured THD flattened near 2%
    // and the unit stopped responding to drive. A valve stage gets denser as it
    // is driven, so the weight keeps climbing past the clamp on a square-root
    // law. At depth 0 this is exactly the previous expression, which lets a
    // tuning sweep compare builds without a source edit.
#ifndef YINYENG_LEVEL_DENSITY
    // Mirrors the CMake default so a build that forgets the definition still
    // ships the tuned voicing rather than the pre-change law.
    #define YINYENG_LEVEL_DENSITY 1.5f
#endif
    // Cast rather than suffix the literal: the build passes this as a plain
    // CMake value, and "0f" would lex as a malformed octal constant while
    // "0.0f" would silently promote the product below to double.
    //
    // Clamped at compile time. A negative depth would subtract density as the
    // program gets louder, which inverts the residual instead of voicing it,
    // and 1.5 is the largest depth the engine contracts accept: 2.0 fails
    // testAdaaReducesHarmonicAliasFold and starts reaching the output ceiling
    // at +24 dB input. Values outside 0..1.5 are therefore not a supported
    // voicing, so a bad build knob is corrected here rather than acted on.
    constexpr float kLevelDensity = std::clamp(static_cast<float>(YINYENG_LEVEL_DENSITY),
                                              0.0f, 1.5f);
    // Exponent on the level-tracking density shape. The square root below makes
    // the residual settle onto a half-power law once the density clamp is
    // passed, so the measured THD-versus-output slope saturates near 0.5 dB/dB
    // no matter how the depth is raised. Raising this exponent lifts the slope
    // monotonically but only weakly -- at depth 1.5 the balanced-path slope
    // measures 0.53 / 0.68 / 0.78 for exponents 0.5 / 1.0 / 1.5 -- because the
    // drive tanh saturation, not this weight, sets most of the slope. 0.5 is
    // the shipped voicing and keeps std::sqrt, so the default build is
    // unchanged.
#ifndef YINYENG_DENSITY_EXP
    #define YINYENG_DENSITY_EXP 0.5f
#endif
    // Clamped at compile time: below 0.25 the residual would stop tracking
    // drive at all, and above 1.5 the density term outgrows the drive signal
    // and reaches the output ceiling at the top of the sweep.
    constexpr float kDensityExponent = std::clamp(static_cast<float>(YINYENG_DENSITY_EXP),
                                                 0.25f, 1.5f);
    const auto densityFloor = std::min(state.envelope * 3.0f, 1.0f);
    const auto densityOverdrive = std::max(state.envelope * 3.0f - 1.0f, 0.0f);
    const auto densityShape = kDensityExponent == 0.5f
        ? std::sqrt(densityOverdrive)
        : std::pow(densityOverdrive, kDensityExponent);
    const auto programWeight = 0.35f
        + 0.65f * (densityFloor + kLevelDensity * densityShape);

    // Level-tracking drive density. The slope measurements pinned the drive
    // tanh saturation - not the post-shaper weight - as the mechanism setting
    // most of the drive-law slope, so this experimental depth scales the drive
    // argument itself by the same density shape: past the density clamp the
    // saturator is driven deeper as the source gets hotter, and the residual's
    // harmonic content keeps growing with level instead of only its amplitude.
    // It applies to every drive-domain argument (odd/even polynomial drives
    // and the WDF circuit drive) so the two macros deepen in step. 0 is the
    // shipped voicing: the constexpr branch then yields exactly 1.0f and the
    // multiplies below are no-ops, so the default build renders bit-identical
    // output. Clamped at compile time like the other voicing knobs.
#ifndef YINYENG_DRIVE_DENSITY
    #define YINYENG_DRIVE_DENSITY 0.0f
#endif
    constexpr float kDriveDensity = std::clamp(static_cast<float>(YINYENG_DRIVE_DENSITY),
                                               0.0f, 1.5f);
    const auto driveLevelGain = kDriveDensity == 0.0f
        ? 1.0f
        : 1.0f + kDriveDensity * densityShape;

    // The drive tanh is itself a nonlinearity: evaluated directly it folds
    // harmonics exactly like the residuals it feeds. ADAA-1 in the drive
    // domain t = k*x (antiderivative ln cosh t) interval-averages it, which
    // measurably lowers the folded floor under every downstream stage.
    // When antialiasing is off the states still track the drive argument so
    // re-enabling never starts from stale history.
    const auto driveTanh = [this](float t, AdaaState& adaaState, bool enabled) noexcept {
        if (!enabled) {
            adaaState.lastInput = t;
            adaaState.antiderivativeValid = false;
            return fastTanh(t);
        }
        // The direct tanh is only the fallback, so it is evaluated on demand.
        return antialiasAdaa(adaaState, t, [t] { return fastTanh(t); }, adaaLogCosh);
    };
    // The YANG branch is driven separately so the odd-side experiment can be
    // swept without deepening the even stage. 0 applies the density gain to
    // both drives, 1 applies it to the YIN drive only.
    //
    // 1 is the default because the measured even behaviour is a property of
    // its own residual, not of this knob: the second harmonic of x^2 and x^4
    // collapses once the drive tanh approaches a square, which
    // docs/validation/2026-09-29-even-path-decline/REPORT.md separates from the
    // odd path's antiphase null and attributes to plain saturation. Deepening
    // the even drive with the source level only moves that collapse earlier -
    // it does not create a new failure and does not fix one. Measured on the
    // 2026-09-29 slope metric, k=1.0 applied to both drives drops the even
    // slope to 0.085, while the YIN-only shape leaves it at the shipped 0.385
    // and lifts the balanced path to 1.132.
#ifndef YINYENG_DRIVE_DENSITY_EVEN
    #define YINYENG_DRIVE_DENSITY_EVEN 1
#endif
    constexpr bool kDriveDensityOnEven =
        YINYENG_DRIVE_DENSITY_EVEN == 0;
    const auto tOdd = input * oddDrive * driveLevelGain;
    const auto tEven = evenInput * evenDrive
                     * (kDriveDensityOnEven ? driveLevelGain : 1.0f);
    const auto xOdd = driveTanh(tOdd, adaa.driveOdd, antialias);
    const auto xEven = driveTanh(tEven, adaa.driveEven, antialias);
    // Peak followers feeding the fundamental-compensation estimate below.
    // Instant attack, program-envelope release: they track the fundamental
    // amplitudes of the input and of the post-ADAA drive signal, so the
    // estimate sees the attenuation the drive divided difference actually
    // applied instead of a static tanh guess.
    state.inputPeakEnv = std::max(std::abs(input),
                                  state.inputPeakEnv * envelopeReleaseCoefficient);
    state.inputPeakSmooth = state.inputPeakEnv >= state.inputPeakSmooth
        ? state.inputPeakEnv
        : peakSmoothCoefficient * state.inputPeakSmooth + (1.0f - peakSmoothCoefficient) * state.inputPeakEnv;
    // Mean-square follower for xOdd's fundamental amplitude estimate. A peak
    // follower reads |xOdd|max, but once the drive tanh clips, the
    // fundamental exceeds the peak by up to 4/pi and a peak-based estimate
    // under-compensates by the same 27%. sqrt(2*mean(x^2)) equals the peak
    // for a sine and 1.41x for a square (true fund 1.27x), tracking the
    // describing functions' amplitude much more closely through saturation.
    state.oddPowerEnv = envelopeReleaseCoefficient * state.oddPowerEnv
                      + (1.0f - envelopeReleaseCoefficient) * xOdd * xOdd;
    const auto xEven2 = xEven * xEven;

    // YIN odd residual: the linear drive minus OddOrderShaper's arctan curve, ~ +0.82 t^3 at small signal.
    // It shapes the linear drive tOdd: the old polynomial on the drive tanh's output folded into an H3 null.
    // The curvature follows a sign-blind peak of tOdd, so h3 > h5 > h7 > h9 at every level, with no nulls.
    const auto oddEnvelope = state.inputPeakSmooth * oddDrive * driveLevelGain;
    const auto oddEnvelope2 = oddEnvelope * oddEnvelope;
    const auto oddCurvature = kOddRestCurvature * (1.0f + oddEnvelope2 / (oddEnvelope2 + 1.0f));
    const auto curvature = static_cast<double>(oddCurvature);
    // The direct curve is only the fallback under antialiasing, so it is evaluated on demand.
    const auto oddDirect = [tOdd, curvature] { return static_cast<float>(oddShape(tOdd, curvature)); };
    auto oddShaped = 0.0f;
    // The linear term and its compensation take the window a straight line gets from the same ADAA:
    // ADAA-2 passes (x0 + x1 + x2) / 3 (one sample late), ADAA-1 the two-point mean (half a sample).
    auto shaperBasis = input;
    // The stencil runs on u = g t, where the curve atan u does not move with g, so its cache holds across samples.
    const auto uOdd = tOdd * oddCurvature;
    if (antialias && yinMacro > 0.0f) {
        const auto uDirect = [uOdd] { return static_cast<float>(oddShape(uOdd, 1.0)); };
        oddShaped = antialiasResidual(adaa.odd, uOdd, uDirect,
                                      [](double u) noexcept { return oddShape(u, 1.0); },
                                      [](double u) noexcept { return oddShapeAntiderivatives(u, 1.0); },
                                      [](double u) noexcept { return oddShapeSecond(u, 1.0); })
                  / ((oddCurvature + state.oddCurvature1 + state.oddCurvature2) / 3.0f);
        shaperBasis = adaa2Enabled ? (input + state.in1 + state.in2) / 3.0f : 0.5f * (input + state.in1);
    } else {
        skipResidual(adaa.odd, uOdd);
        oddShaped = yinMacro > 0.0f ? oddDirect() : 0.0f;
    }
    state.oddCurvature2 = state.oddCurvature1;
    state.oddCurvature1 = oddCurvature;
    auto oddResidual = shaperBasis * oddDrive * driveLevelGain - oddShaped;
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
    // programWeight itself is computed next to the drive terms above: the
    // drive-density experiment scales the tanh arguments by the same density
    // shape, so the shape is evaluated before the drive stage rather than here.
    // Antiderivative antialiasing of the analytic polynomial residuals,
    // evaluated in the tanh drive domain. The WDF circuit cascade below
    // keeps its direct evaluation path; only these band-limited terms use
    // ADAA, so the public even/odd contracts and the silence contract are
    // untouched. With antialiasing disabled the expressions reduce to the
    // exact previous direct evaluations.
    const auto hotKnee = std::clamp((state.envelope - kHotKneeStart) / (kHotKneeFull - kHotKneeStart),
                                    0.0f, 1.0f);
    const auto evenPoly = static_cast<float>(kEvenPoly) * (0.75f * even2 + 0.25f * even4);
    // The direct forms are only fallbacks under antialiasing, so they are evaluated on demand.
    const auto evenBaseDirect = [xEven, evenPoly] {
        return evenPoly + static_cast<float>(kEvenUpper * evenUpper(xEven, kEvenKnee));
    };
    const auto evenHotDirect = [xEven, evenPoly] {
        return evenPoly + static_cast<float>(kEvenUpper * evenUpper(xEven, kEvenKneeHot));
    };
    const auto evenDirect = [&] {
        const auto base = evenBaseDirect();
        return base + hotKnee * (evenHotDirect() - base);
    };
    auto evenResidual = 0.0f;
    if (antialias) {
        if (yangMacro > 0.0f) {
            // A form at zero weight only advances its history, which saves its antiderivatives.
            const auto base = hotKnee < 1.0f
                ? antialiasResidual(adaa.even, xEven, evenBaseDirect, adaaEvenResidual,
                                    adaaEvenAntiderivatives,
                                    [](double t) noexcept { return adaaEvenAntiderivatives(t).second; })
                : skipResidual(adaa.even, xEven);
            const auto hot = hotKnee > 0.0f
                ? antialiasResidual(adaa.evenHot, xEven, evenHotDirect, evenHotResidual,
                                    evenHotAntiderivatives,
                                    [](double t) noexcept { return evenHotAntiderivatives(t).second; })
                : skipResidual(adaa.evenHot, xEven);
            evenResidual = base + hotKnee * (hot - base);
        } else {
            skipResidual(adaa.even, xEven);
            skipResidual(adaa.evenHot, xEven);
            // At yang 0 the even residual is multiplied by zero, so it stays unevaluated.
        }
    } else {
        // Keep the residual input history current so re-enabling
        // antialiasing never divides across the disabled span.
        adaa.even.x0 = adaa.even.x1;
        adaa.even.x1 = xEven;
        adaa.even.antiderivativesValid = false;
        skipResidual(adaa.evenHot, xEven);
        evenResidual = yangMacro > 0.0f ? evenDirect() : 0.0f;
    }
#if YINYENG_ODD_TOPOLOGY == 1
    {
        // Post-saturate experiment: the polynomial acts on the linear drive
        // signal and a single tanh bounds it, so there is one source of
        // third-harmonic compression and no antiphase null. The composite
        // has no antiderivative, so this path is direct evaluation; the ADAA
        // state above still tracked xOdd, keeping the shipped topology's
        // history valid. Bounded to +-1 for any finite input.
        const auto s = static_cast<double>(tOdd);
        const auto s3 = s * s * s;
        oddResidual = fastTanh(static_cast<float>(0.75 * s3 + 0.25 * s3 * s * s));
    }
#endif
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
    const auto triodeBias = kGridBiasDepth * std::min(state.gridBias, 2.0f);

    // Push-pull odd projection of a biased soft-saturation curve:
    // r(x) = 1/2 [F(x+b) - F(b-x)] is structurally odd-symmetric and exactly
    // zero at x = 0 for any bias b, so the public silence and odd-family
    // contracts hold by construction, not by trimming. The bias also lowers
    // the small-signal gain F'(b), giving program-dependent compression.
    const auto triodeSat = [](float v) noexcept {
        return fastTanh(v * kTriodeSatDrive);
    };
    // The stage is driven by the YIN branch's own band-limited drive signal
    // xOdd, so its bias ripple cannot amplitude-modulate the YANG even path
    // (a real push-pull pair shares the grid bias memory but separate plates
    // see separate signals - the public macro contracts follow the same
    // separation).
    const auto triodeIn = xOdd;
    // Only needed when the ADAA estimate below is unavailable.
    const auto triodeDirect = [&] {
        return 0.5f * (triodeSat(triodeIn + triodeBias) - triodeSat(triodeBias - triodeIn));
    };
    // ADAA-1 for the biased triode residual, evaluated in the drive domain
    // t = k*xOdd with the current bias c = k*triodeBias. Falls back to the
    // direct residual for tiny steps exactly like the polynomial paths.
    const auto triodeDrive = kTriodeAdaaDrive;
    const auto biasShift = triodeDrive * triodeBias;
    auto triodeAntialiased = false;
    float triodeResidual = 0.0f;
    if (antialias && yinMacro > 0.0f) {
        // Inlined ADAA-1 (same rules as antialiasAdaa): the antiderivative
        // depends on the per-sample bias argument, so nothing carries over.
        const auto x1 = triodeIn;
        const auto x0 = adaa.triode.lastInput;
        const auto step = x1 - x0;
        const auto span = triodeDrive * step;
        if (std::abs(span) < kTanhSeriesMaxSpan) {
            const auto mid = triodeDrive * 0.5f * (x0 + x1);
            triodeResidual = 0.5f * (tanhIntervalMean(mid + biasShift, span)
                                     - tanhIntervalMean(biasShift - mid, span));
            triodeAntialiased = true;
            adaa.triode.lastInput = x1;
        } else {
            const auto k = static_cast<double>(triodeDrive);
            const auto value = (triodeLogCoshHalf(k * x1, biasShift) - triodeLogCoshHalf(k * x0, biasShift))
                             / (static_cast<double>(kTriodeAdaaDrive)
                                * (static_cast<double>(x1) - static_cast<double>(x0)));
            triodeResidual = static_cast<float>(value);
            triodeAntialiased = true;
            adaa.triode.lastInput = x1;
        }
    } else {
        adaa.triode.lastInput = triodeIn;
    }
    // At yin 0 the odd residuals are multiplied by zero, so their direct forms are not evaluated.
    if (!triodeAntialiased && yinMacro > 0.0f)
        triodeResidual = triodeDirect();

    // Fundamental compensation (see the constants near the top): remove the
    // odd branch's estimated fundamental so the yin macro changes colour
    // without changing loudness. The shaper term is analytic: its describing
    // function at the input peak, on the window its own ADAA applies. The
    // triode term needs three measured quantities, not envelope-domain guesses:
    //
    //   oddFund      - sqrt(2*mean(xOdd^2)) estimate of the post-ADAA drive
    //                  signal's fundamental amplitude, i.e. the amplitude
    //                  the describing functions actually see. A static tanh
    //                  of the input envelope cannot know how strongly the
    //                  drive divided difference attenuated xOdd at the
    //                  program frequency, and a peak read misses the 4/pi
    //                  fundamental overshoot once xOdd clips. On rising
    //                  edges the power follower is still warming up, so a
    //                  calibrated analytic estimate (describing function of
    //                  the drive tanh over the instant-attack input peak)
    //                  takes over until the measurement catches up — without
    //                  it the compensation slept through transients and the
    //                  residual's own fundamental leaked into the attack.
    //   driveRatio   - oddFund / inputPeakEnv = the drive path's true
    //                  fundamental gain, including ADAA attenuation.
    //   basis        - the engine input delayed through a window matching the
    //                  triode path's one-sample lag (cascaded means, the raw
    //                  sample for direct). A harmonic-free basis: subtracting
    //                  a copy of xOdd or of the residual also removes the
    //                  harmonics xOdd carries, which measurably flattened the
    //                  density law.
    //
    // The subtracted fundamental then equals desc(X) * X * W(input) — the
    // same describing gain, amplitude and window lag the residual's own
    // fundamental experienced — so the cancellation tracks whichever
    // evaluation path produced the residual instead of collapsing the
    // output H1 at 9 kHz (testAdaa2LowersInharmonicFloor).
    const auto measuredOddFund = std::sqrt(2.0f * std::max(state.oddPowerEnv, 0.0f));
    // The symmetric power follower needs ~80 ms to read a new fundamental
    // amplitude, so during attacks the estimate — and with it the whole
    // compensation — was still warming up and the residual's fundamental
    // leaked into the transient. The analytic predictor instead applies the
    // drive tanh's describing function to the instant-attack input peak
    // follower, so it is already correct one cycle into a transient. It is
    // only ever a fast lower bound: a slow tracker calibrates it against the
    // measured amplitude, absorbing the drive ADAA window's frequency
    // attenuation (measured/analytic ≈ 0.85 at 9 kHz, ≈0.56 at 15 kHz), so at
    // steady state the measured value wins and nothing changes. During a
    // rising edge the tracker cannot chase the transient dip, so the
    // calibrated analytic term leads until the power envelope catches up.
    auto oddFund = measuredOddFund;
    if constexpr (kFundComp > 0.0f) {
        const auto analyticOddFund = kAnalyticDerate
            * tanhDriveFundamental(oddDrive * state.inputPeakSmooth);
        // Near silence there is no measurement to calibrate against; relax
        // back to the neutral model so the next attack starts fully engaged.
        const auto calTarget = analyticOddFund > 1.0e-5f
            ? std::clamp(measuredOddFund / analyticOddFund,
                         kFundCompCalMin, kFundCompCalMax)
            : kFundCompCalMax;
        state.oddFundCal = oddFundCalCoefficient * state.oddFundCal
                         + (1.0f - oddFundCalCoefficient) * calTarget;
        oddFund = std::max(measuredOddFund,
                           analyticOddFund * state.oddFundCal);
    }
    const auto envAmp = std::min(oddFund, 1.4f);
    const auto envAmp2 = envAmp * envAmp;
#if YINYENG_ODD_TOPOLOGY == 1
    // The post-saturate residual's fundamental follows a different law; only
    // the triode term is compensated until topology 1 is calibrated.
    const auto compShaper = 0.0f;
#else
    // The shaper residual's fundamental per unit input, exact for a sine whose peak is the shaper's envelope.
    const auto shaperRoot = std::sqrt(1.0f + oddCurvature * oddCurvature * oddEnvelope2);
    const auto compShaper = oddDrive * driveLevelGain * (shaperRoot - 1.0f) / (shaperRoot + 1.0f);
#endif
    // The triode describing coefficient is evaluated at the UNBIASED
    // operating point: the biased fit dips as gridBias climbs, which let the
    // compensation weaken exactly at high macro settings and made the H3/H1
    // growth curve non-monotonic (testMacroHarmonicGrowthIsMonotonic). The
    // bias still shapes the residual itself; only the estimate ignores it.
    const auto compTriode = std::min(
        1.2f - 0.405f * envAmp2 + 0.114f * envAmp2 * envAmp2, 1.1f);
    const auto driveRatio = state.inputPeakSmooth > 1.0e-6f
        ? std::min(oddFund / state.inputPeakSmooth, 4.0f)
        : oddDrive;
    // Lag-matched fundamental basis for the triode. Its fundamental reaches the
    // output one sample behind the input (drive ADAA-1 plus its own ADAA-1),
    // so the subtraction basis is the two-cascaded-means window (lag 1.0,
    // gain cos^2(w/2)) rather than the raw input. A raw or early-tapped basis
    // lands partially antiphase at high program frequencies and cancels the
    // dry fundamental instead of the residual's.
    const auto triodeBasis = antialias
        ? 0.25f * (input + 2.0f * state.in1 + state.in2)
        : input;
    // Level taper: full compensation through the reference band where the
    // level-neutral contract is measured, relaxing toward heavy drive. A share
    // of the residual fundamental is deliberately left in at hot levels, the
    // way the uncompensated unit masked its top-of-travel H3 dip; the density
    // slope (+12 -> +24 dB input) and the punish level match depend on it.
    // The knee sits at 0.7 (was 0.55): the shaper residual's fundamental grows
    // with the drive instead of saturating like the old polynomial's, and the
    // share left in from 0.55 pushed a 0.8 sine into the output ceiling, whose
    // opposing H3 then fell under H5. 0.65 broke the punish level match
    // (1.75 dB), 0.75 the density slope (12.3 dB).
    constexpr float kCompTaperKnee = 0.7f;
    const auto taperArg = kCompTaperKnee / std::max(state.inputPeakSmooth, kCompTaperKnee);
    // taperArg is 1.0 at or below the reference band, where most program
    // sits; pow(1, p) is exactly 1 so the libm call only pays off above it.
    const auto compEff = taperArg >= 1.0f
        ? 1.0f
        : std::clamp(std::pow(taperArg,
            static_cast<float>(YINYENG_COMP_TAPER)), 0.15f, 1.0f);
    const auto compScale = kFundComp * compEff;
    // AUTO GAIN removes YIN's level lift, leaving H3 about 20 dB under YANG's H2 at -18 dBFS.
    // Gain rather than drive: more drive pushes the hot end of the macro into the H3 null.
    constexpr float kOddGain = 2.0f;
    const auto oddDelta = kOddGain * yinMacro * programWeight
                        * (oddResidual + kTriodeSatTrim * triodeResidual
                           - compScale * (compShaper * shaperBasis
                                          + kFundCompScale * driveRatio * kTriodeSatTrim * compTriode * triodeBasis));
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
    const auto drift = driftOverrideIndex == driftSampleIndex
        ? driftOverrideValue
        : evaluateDrift(driftSampleIndex, sampleRate);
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
    const auto tCircuit = evenInput * (evenDrive + state.yangBias * (2.0f / 3.0f))
                        * (kDriveDensityOnEven ? driveLevelGain : 1.0f);
    const auto circuitDrive = driveTanh(tCircuit, adaa.driveCircuit, antialias);

    // Coupling capacitor: remove the slowly varying operating-point component
    // before the nonlinear circuit. This is a one-pole companion to a series
    // coupling capacitor and high-value grid leak; it is advanced once per
    // sample so the subsequent positive/negative even probe sees one shared
    // circuit state rather than two competing histories.
    state.circuitCoupling = circuitCouplingCoefficient * state.circuitCoupling
                          + (1.0f - circuitCouplingCoefficient) * circuitDrive;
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
    const auto evenDelta = evenResidualGain * yangMacro * programWeight * kEvenNormalisation
                         * ((1.0f - kCircuitBlend) * polynomialEven
                            + kCircuitBlend * (circuitEven + 0.8f * transformerDensity));

    // DC-block each path independently. Even-order content can still have a
    // non-zero program-dependent mean, despite being centered at x = 0.
    state.dcOdd = dcBlockCoefficient * state.dcOdd + (1.0f - dcBlockCoefficient) * oddDelta;
    state.dcEven = dcBlockCoefficient * state.dcEven + (1.0f - dcBlockCoefficient) * evenDelta;
    const auto blockedOdd = oddDelta - state.dcOdd;
    const auto blockedEven = evenDelta - state.dcEven;

    // Advance the input delay line feeding the compensation basis.
    state.in2 = state.in1;
    state.in1 = input;

    // Fixed makeup so the two macros feel comparable in level; presence gain
    // is applied later in the processor's mix stage, not here. Tripled from the
    // 0.6 matched to the UAD 610 reference, where program material barely changed.
    constexpr float kResidualGain = 1.8f;
    return input + kResidualGain * (blockedOdd + blockedEven);
}

} // namespace yinyeng
