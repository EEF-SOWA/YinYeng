#include "DSP/JilesAthertonTape.h"

#include <algorithm>
#include <cmath>

namespace yinyeng {

namespace {
// Normalised JA units: M in units of Ms and H in units of the Langevin knee a, so Ms = a = 1.
// c = 0.95 keeps 95% of the response reversible: unbiased JA otherwise loses quiet signals in its
// pinning dead zone, and real tape's HF bias linearises the same way. At 0.9 the loop-tip kinks
// alone held 15 kHz at -12 dBFS to -49 dBc of aliasing at 96 kHz.
constexpr double kReversibility = 0.95;
// Pinning k sets the loop width: the field span over which M relaxes onto the anhysteretic curve.
constexpr double kPinning = 0.5;
constexpr double kInversePinning = 1.0 / kPinning;
// Mean-field coupling alpha = 0. At alpha Ms / a = 0.01 it moved the 1 kHz curve by under 0.01 dB,
// yet it fed M into the Langevin argument; without it L(H) is known per field point before the
// RK stages run, each field point's L is shared by stages and samples, and the
// irreversible term needs no division.

// Small-signal dM/dH from the zero state: only the reversible part responds below the pinning.
constexpr double kSmallSignalSlope = kReversibility / 3.0;
// Saturated output (M = Ms) at unity small-signal gain, near the 0.8 ceiling of the tanh stage it
// replaces. Hot top-octave tones can peak above it: the playback inverses lift their ultrasonic products.
constexpr double kSaturatedOutput = 0.85;
constexpr double kOutputScale = kSaturatedOutput;
constexpr double kDrive = 1.0 / (kSaturatedOutput * kSmallSignalSlope);

// Explicit RK on the relaxation toward Man is only accurate for field steps near k: hot highs at
// Eco's rate split into substeps (one step alone left 10 kHz at 0 dBFS aliasing at -15 dBc instead
// of the converged -33). The caps give both solvers the same 8-evaluation worst case per sample.
constexpr double kRk2StepSpan = 1.0 * kPinning;
constexpr double kRk4StepSpan = 2.0 * kPinning;
constexpr int kRk2MaxSubsteps = 4;
constexpr int kRk4MaxSubsteps = 2;

// Record pre-emphasis: a 50 us (3.18 kHz) zero shelved off at +8 dB, so loud highs
// saturate first and the exact inverse de-emphasis turns that into level-dependent HF loss.
constexpr double kEmphasisZeroHz = 3183.1;
constexpr double kEmphasisGain = 2.5;
// Record-path HF loss before the tape (-12 dB shelf from 9 to 36 kHz), undone after playback, so
// quiet highs stay flat. Hot highs are what folds at Eco's 96 kHz: without it 15 kHz at 0 dBFS
// aliased at -40 dBc; with it -51 dBc, while 10 kHz still loses 2.3 dB more than 1 kHz at +6 dBFS.
constexpr double kRecordLossPoleHz = 9000.0;
constexpr double kRecordLossZeroHz = 36000.0;
// Gentle playback head bump.
constexpr double kHeadBumpHz = 60.0;
constexpr double kHeadBumpQ = 1.0;
constexpr double kHeadBumpDb = 1.2;
// Gap and spacing loss as a first-order minimum-phase shelf (no FIR latency): about -0.3 dB at
// 10 kHz and -0.9 dB at 20 kHz, a 15 ips machine. A two-pole lowpass with the same loss turned
// 63 degrees at 20 kHz and dipped partial tape amounts 1.3 dB below the input.
constexpr double kGapLossPoleHz = 28000.0;
constexpr double kGapLossZeroHz = 42000.0;
// ADAA-1 averages adjacent field points: cos(pi f / fs) droop, -2 dB at 20 kHz at 96 kHz. The leaky
// inverse (1 + r) / (1 + r z^-1) leaves -0.3 dB there and its phase lead offsets part of the ADAA
// half-sample lag, so partial tape amounts no longer dip below amount 1. r = 0.5 bounds its
// Nyquist lift to +9.5 dB; the two-tap FIR it replaced left 20 kHz 0.4 dB lower at amount 0.75.
constexpr double kDroopPole = 0.5;
// Below this field step the ADAA quotient is mostly rounding; the trapezoid mean of L replaces it.
constexpr double kAdaaMinStep = 1.0e-4;
// Filter corners stay under Nyquist when the stage is prepared at a host rate.
constexpr double kMaxCornerFraction = 0.45;

// Slow demagnetising leak: remanence left by an asymmetric transient cannot add lasting even content.
constexpr double kLeakMs = 200.0;
// Digital silence: after the hold the leak speeds up and the state clears once the output is
// under -120 dBFS, so the host silence skip (-100 dBFS) sees silence within ~50 ms.
constexpr double kSilenceFloor = 1.0e-6;
constexpr double kSilenceHoldMs = 5.0;
constexpr double kDemagMs = 1.0;
constexpr double kSilenceFlush = 1.0e-6;
// Below this a state is inaudible and only keeps the stage from returning to exact zero.
constexpr double kTinyState = 1.0e-20;

double flushTiny(double value) noexcept {
    return std::abs(value) < kTinyState ? 0.0 : value;
}

// Langevin L(q) = coth q - 1/q, its antiderivative F = ln(sinh q / q) and L' on a Hermite
// table, cheaper per field point than the closed forms' expm1, log and divisions.
constexpr int kLangevinTableSize = 1024;
constexpr double kLangevinTableMax = 16.0;
constexpr double kLangevinTableStep = kLangevinTableMax / kLangevinTableSize;

struct LangevinNode {
    double antiderivative;
    double value;
    double slope;
};

struct LangevinTable {
    LangevinNode nodes[kLangevinTableSize + 1];

    LangevinTable() noexcept {
        for (int index = 0; index <= kLangevinTableSize; ++index) {
            const auto q = kLangevinTableStep * index;
            auto& node = nodes[index];
            if (q < 0.05) {
                // coth q - 1/q cancels here; the series is exact to ~1e-15.
                const auto q2 = q * q;
                node.antiderivative = q2 * (1.0 / 6.0 - q2 * (1.0 / 180.0 - q2 * (1.0 / 2835.0 - q2 / 37800.0)));
                node.value = q * (1.0 / 3.0 - q2 * (1.0 / 45.0 - q2 * (2.0 / 945.0 - q2 / 4725.0)));
                node.slope = 1.0 / 3.0 - q2 * (1.0 / 15.0 - q2 * (2.0 / 189.0 - q2 / 675.0));
                continue;
            }
            const auto coth = 1.0 / std::tanh(q);
            node.antiderivative = std::log(std::sinh(q) / q);
            node.value = coth - 1.0 / q;
            node.slope = 1.0 / (q * q) - (coth * coth - 1.0);
        }
    }
};

// Built at load time, never on the audio thread.
const LangevinTable langevinTable;

// Evaluated on |q| so L stays exactly odd and F exactly even.
void langevin(double q, double& value, double& antiderivative) noexcept {
    const auto magnitude = std::abs(q);
    if (!(magnitude < kLangevinTableMax)) {
        // Past the table coth q is 1 to double precision.
        value = std::copysign(1.0 - 1.0 / magnitude, q);
        antiderivative = magnitude - std::log(2.0 * magnitude);
        return;
    }
    const auto position = magnitude / kLangevinTableStep;
    const auto index = static_cast<int>(position);
    const auto t = position - index;
    const auto& lower = langevinTable.nodes[index];
    const auto& upper = langevinTable.nodes[index + 1];
    const auto u = 1.0 - t;
    const auto h00 = (1.0 + 2.0 * t) * u * u;
    const auto h10 = t * u * u * kLangevinTableStep;
    const auto h01 = t * t * (3.0 - 2.0 * t);
    const auto h11 = -t * t * u * kLangevinTableStep;
    value = std::copysign(h00 * lower.value + h10 * lower.slope + h01 * upper.value + h11 * upper.slope, q);
    antiderivative = h00 * lower.antiderivative + h10 * lower.value + h01 * upper.antiderivative + h11 * upper.value;
}

double cornerTan(double hz, double sampleRate) noexcept {
    return std::tan(M_PI * std::min(hz, kMaxCornerFraction * sampleRate) / sampleRate);
}

double perSampleDecay(double ms, double sampleRate) noexcept {
    return std::exp(-1000.0 / (ms * sampleRate));
}

// JA with alpha = 0 (Chowdhury's dM/dt over dH/dt) splits exactly into M = c L(H) + Mi: the
// reversible part is a static curve, and dMi/dH relaxes Mi toward (1 - c) L(H) at rate 1/k, only
// in the direction the field moves. On u = direction * Mi over the field length scaled by 1/k the
// slope is max(direction (1 - c) L - u, 0): the sign flips and scale leave the loop-carried chain.
double irreversibleSlope(double directed, double value, double targetScale) noexcept {
    return std::max(targetScale * value - directed, 0.0);
}

// Advances Mi along the field ramp from previousField (L = previousValue) to field (L = value).
// A free function so the compiler inlines it into its one caller.
double magnetise(double irreversible, double previousField, double previousValue, double field, double value, bool rk4) noexcept {
    const auto step = field - previousField;
    if (step == 0.0)
        return irreversible;
    // JA is rate independent: integrate over H along the linear field ramp, so dH/dt never appears.
    const auto direction = step > 0.0 ? 1.0 : -1.0;
    // Both spans are powers of two, so the multiply is exact.
    const auto inverseSpan = rk4 ? 1.0 / kRk4StepSpan : 1.0 / kRk2StepSpan;
    const auto maxSubsteps = rk4 ? kRk4MaxSubsteps : kRk2MaxSubsteps;
    const auto count = 1 + static_cast<int>(std::min(std::abs(step) * inverseSpan, static_cast<double>(maxSubsteps - 1)));
    const auto h = count == 1 ? step : step / static_cast<double>(count);
    // Exact rewrites: direction flips sign and k is a power of two.
    const auto length = std::abs(h) * kInversePinning;
    const auto targetScale = direction * (1.0 - kReversibility);
    auto u = direction * irreversible;
    // One Heun step is the common case on programme material: no substep loop.
    if (count == 1 && !rk4) {
        const auto k1 = irreversibleSlope(u, previousValue, targetScale);
        const auto k2 = irreversibleSlope(u + length * k1, value, targetScale);
        return direction * std::clamp(u + 0.5 * length * (k1 + k2), kReversibility - 1.0, 1.0 - kReversibility);
    }
    auto startValue = previousValue;
    for (int index = 0; index < count; ++index) {
        const auto start = previousField + h * static_cast<double>(index);
        auto endValue = value;
        double unused = 0.0;
        if (index + 1 < count)
            langevin(start + h, endValue, unused);
        if (rk4) {
            double midValue = 0.0;
            langevin(start + 0.5 * h, midValue, unused);
            const auto k1 = irreversibleSlope(u, startValue, targetScale);
            const auto k2 = irreversibleSlope(u + 0.5 * length * k1, midValue, targetScale);
            const auto k3 = irreversibleSlope(u + 0.5 * length * k2, midValue, targetScale);
            const auto k4 = irreversibleSlope(u + length * k3, endValue, targetScale);
            u += length * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
        } else {
            // Heun: the explicit trapezoid keeps the irreversible kick when the predictor overshoots.
            const auto k1 = irreversibleSlope(u, startValue, targetScale);
            const auto k2 = irreversibleSlope(u + length * k1, endValue, targetScale);
            u += 0.5 * length * (k1 + k2);
        }
        u = std::clamp(u, kReversibility - 1.0, 1.0 - kReversibility);
        startValue = endValue;
    }
    return direction * u;
}
} // namespace

double JilesAthertonTape::Biquad::process(double input) noexcept {
    const auto output = b0 * input + s1;
    s1 = b1 * input - a1 * output + s2;
    s2 = b2 * input - a2 * output;
    return output;
}

double JilesAthertonTape::Biquad::processFirstOrder(double input) noexcept {
    const auto output = b0 * input + s1;
    s1 = b1 * input - a1 * output;
    return output;
}

void JilesAthertonTape::Biquad::flush() noexcept {
    s1 = flushTiny(s1);
    s2 = flushTiny(s2);
}

void JilesAthertonTape::Biquad::clear() noexcept {
    s1 = 0.0;
    s2 = 0.0;
}

// First-order shelf (zero at zeroHz, pole at poleHz) by the prewarped bilinear transform.
JilesAthertonTape::Biquad JilesAthertonTape::firstOrderShelf(double zeroHz, double poleHz, double sampleRate) noexcept {
    const auto zero = 1.0 / cornerTan(zeroHz, sampleRate);
    const auto pole = 1.0 / cornerTan(poleHz, sampleRate);
    const auto norm = 1.0 / (pole + 1.0);
    Biquad shelf;
    shelf.b0 = (zero + 1.0) * norm;
    shelf.b1 = (1.0 - zero) * norm;
    shelf.a1 = (1.0 - pole) * norm;
    return shelf;
}

// The shelves are minimum phase, so swapping zero and pole gives the exact stable inverse.
JilesAthertonTape::Biquad JilesAthertonTape::inverseOf(const Biquad& shelf) noexcept {
    Biquad inverse;
    inverse.b0 = 1.0 / shelf.b0;
    inverse.b1 = shelf.a1 / shelf.b0;
    inverse.a1 = shelf.b1 / shelf.b0;
    return inverse;
}

void JilesAthertonTape::prepare(double sampleRate) noexcept {
    const auto rate = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 48000.0;
    preEmphasis = firstOrderShelf(kEmphasisZeroHz, kEmphasisGain * kEmphasisZeroHz, rate);
    deEmphasis = inverseOf(preEmphasis);
    recordLoss = firstOrderShelf(kRecordLossZeroHz, kRecordLossPoleHz, rate);
    recordInverse = inverseOf(recordLoss);
    // The drive and output scale ride in the record-loss pair's numerators: no per-sample multiply.
    recordLoss.b0 *= kDrive;
    recordLoss.b1 *= kDrive;
    recordInverse.b0 *= kOutputScale;
    recordInverse.b1 *= kOutputScale;
    gapLoss = firstOrderShelf(kGapLossZeroHz, kGapLossPoleHz, rate);

    {
        const auto omega = 2.0 * M_PI * kHeadBumpHz / rate;
        const auto gain = std::pow(10.0, kHeadBumpDb / 40.0);
        const auto alpha = std::sin(omega) / (2.0 * kHeadBumpQ);
        const auto a0 = 1.0 + alpha / gain;
        headBump = {};
        headBump.b0 = (1.0 + alpha * gain) / a0;
        headBump.b1 = -2.0 * std::cos(omega) / a0;
        headBump.b2 = (1.0 - alpha * gain) / a0;
        headBump.a1 = headBump.b1;
        headBump.a2 = (1.0 - alpha / gain) / a0;
    }
    droopCompensation = {};
    droopCompensation.b0 = 1.0 + kDroopPole;
    droopCompensation.a1 = kDroopPole;

    leakCoefficient = perSampleDecay(kLeakMs, rate);
    demagCoefficient = perSampleDecay(kDemagMs, rate);
    silenceHoldSamples = static_cast<std::size_t>(kSilenceHoldMs * 0.001 * rate);
    reset();
}

void JilesAthertonTape::reset() noexcept {
    preEmphasis.clear();
    deEmphasis.clear();
    headBump.clear();
    recordLoss.clear();
    recordInverse.clear();
    gapLoss.clear();
    droopCompensation.clear();
    irreversible = 0.0;
    previousField = 0.0;
    previousValue = 0.0;
    previousAntiderivative = 0.0;
    quietSamples = 0;
    fresh = true;
}

void JilesAthertonTape::copyStateFrom(const JilesAthertonTape& other) noexcept {
    irreversible = other.irreversible;
    fresh = other.fresh && fresh;
}

float JilesAthertonTape::processTaped(float input, float amount) noexcept {
    fresh = false;
    const auto dry = std::isfinite(input) ? input : 0.0f;
    const auto x = static_cast<double>(dry);
    quietSamples = std::abs(x) < kSilenceFloor ? std::min(quietSamples + 1, silenceHoldSamples + 1) : 0;
    const auto silent = quietSamples > silenceHoldSamples;

    const auto field = recordLoss.processFirstOrder(preEmphasis.processFirstOrder(x));
    double value = 0.0;
    double antiderivative = 0.0;
    langevin(field, value, antiderivative);
    const auto step = field - previousField;
    // ADAA-1 on the static reversible curve: the mean of L over the field ramp, not its end value.
    const auto reversibleMean = std::abs(step) > kAdaaMinStep
        ? (antiderivative - previousAntiderivative) / step
        : 0.5 * (value + previousValue);
    const auto previousIrreversible = irreversible;
    irreversible = magnetise(irreversible, previousField, previousValue, field, value, solver == Solver::rk4);
    // The trapezoid mean keeps the irreversible part on the ADAA output's half-sample timing.
    const auto magnetisation = kReversibility * reversibleMean + 0.5 * (irreversible + previousIrreversible);
    irreversible = flushTiny(irreversible * (silent ? demagCoefficient : leakCoefficient));
    previousField = field;
    previousValue = value;
    previousAntiderivative = antiderivative;

    const auto played = deEmphasis.processFirstOrder(recordInverse.processFirstOrder(magnetisation));
    const auto taped = gapLoss.processFirstOrder(headBump.process(droopCompensation.processFirstOrder(played)));
    // Filter states decay toward denormals only on quiet input, so they are flushed only then.
    if (quietSamples > 0)
        for (auto* section : {&preEmphasis, &recordLoss, &recordInverse, &deEmphasis, &droopCompensation, &headBump, &gapLoss})
            section->flush();
    if (silent && std::abs(taped) < kSilenceFlush) {
        reset();
        return dry - amount * dry;
    }
    return dry + amount * (static_cast<float>(taped) - dry);
}

void JilesAthertonTape::process(float* samples, std::size_t count, float amount) noexcept {
    if (!(amount > 0.0f) || !std::isfinite(amount)) {
        if (!fresh)
            reset();
        return;
    }
    const auto clampedAmount = std::min(amount, 1.0f);
    for (std::size_t index = 0; index < count; ++index)
        samples[index] = processTaped(samples[index], clampedAmount);
}

void JilesAthertonTape::processStereo(JilesAthertonTape& left, JilesAthertonTape& right,
                                      float* leftSamples, float* rightSamples,
                                      std::size_t count, float amount) noexcept {
    if (!(amount > 0.0f) || !std::isfinite(amount)) {
        if (!left.fresh)
            left.reset();
        if (!right.fresh)
            right.reset();
        return;
    }
    const auto clampedAmount = std::min(amount, 1.0f);
    // Interleaving two independent tape channels lets OoO cores overlap both serial biquad + RK chains.
    for (std::size_t index = 0; index < count; ++index) {
        leftSamples[index] = left.processTaped(leftSamples[index], clampedAmount);
        rightSamples[index] = right.processTaped(rightSamples[index], clampedAmount);
    }
}

} // namespace yinyeng
