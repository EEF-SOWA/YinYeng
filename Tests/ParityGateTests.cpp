#include "DSP/YinYengDSP.h"
#include "support/Require.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

// Gate tests on the whole Processor that guard the YIN = odd / YANG = even
// contract (docs/plans/2026-11-23-saturation-research.md, section 1). Every
// assertion holds on the current code; measured values sit next to each
// threshold so a future DSP change can be judged against them.

namespace {
// Thresholds, each with the value measured on the current code (96 kHz, 2x0.15 / yin or yang = 1):
// two-tone: YIN odd3+ minus even = 72.8 dB, YANG even minus odd3+ = 131.0 dB (odd side is at the float noise
// floor, so 100 dB rather than a 6 dB margin keeps the gate stable across compilers).
constexpr double kYinTwoToneMarginDb = 61.0, kYangTwoToneMarginDb = 100.0;
// sign flip: YIN even part -240 dB re output (bit-exact antisymmetry, 120 dB of rounding slack);
// YANG residual odd part -42.1 dB re residual.
constexpr double kYinSignFlipMaxDb = -120.0, kYangSignFlipMaxDb = -36.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kRate = 96000.0; // internal rate: Processor is driven directly, no host oversampler
constexpr std::size_t kWarmup = 16384;
constexpr std::size_t kWindow = 65536; // bin spacing 1.4648 Hz; all test tones sit exactly on a bin

yinyeng::Parameters makeParams(float yin, float yang) {
    yinyeng::Parameters parameters;
    parameters.yin = yin;
    parameters.yang = yang;
    parameters.mix = 1.0f;
    parameters.outputDb = 0.0f;
    parameters.autoGain = false;
    return parameters;
}

std::vector<float> render(const yinyeng::Parameters& parameters, const std::vector<float>& input) {
    yinyeng::Processor processor;
    processor.prepare(kRate, input.size());
    processor.setParameters(parameters);
    std::vector<float> left = input;
    std::vector<float> right = input;
    processor.processStereo(left.data(), right.data(), left.size());
    return left;
}

// Hann-windowed single-bin magnitude over [kWarmup, kWarmup + kWindow), bin units.
double binMagnitude(const std::vector<float>& signal, int bin) {
    const double omega = 2.0 * kPi * bin / static_cast<double>(kWindow);
    double real = 0.0, imag = 0.0;
    for (std::size_t index = 0; index < kWindow; ++index) {
        const double window = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(index) / kWindow);
        const double sample = signal[kWarmup + index] * window;
        real += sample * std::cos(omega * static_cast<double>(index));
        imag -= sample * std::sin(omega * static_cast<double>(index));
    }
    return 4.0 * std::sqrt(real * real + imag * imag) / static_cast<double>(kWindow);
}

double toDb(double value) { return 20.0 * std::log10(std::max(value, 1.0e-12)); }

std::vector<float> sine(int bin, float amplitude, std::size_t numSamples) {
    std::vector<float> out(numSamples);
    for (std::size_t index = 0; index < numSamples; ++index)
        out[index] = amplitude * static_cast<float>(std::sin(2.0 * kPi * bin * static_cast<double>(index) / kWindow));
    return out;
}

// ---- 1) two-tone parity ----------------------------------------------------

struct TwoToneResult {
    double fundamentalDb = 0.0;   // mean of the f1/f2 bins
    double maxEvenDb = -300.0;    // max over m+n even products (order 2..6)
    double maxOddHighDb = -300.0; // max over m+n odd products of order 3..7
};

TwoToneResult measureTwoTone(const yinyeng::Parameters& parameters) {
    constexpr int k1 = 683, k2 = 935; // ~1000.5 Hz and ~1369.7 Hz
    constexpr float amplitudePerTone = 0.15f;
    auto x = sine(k1, amplitudePerTone, kWarmup + kWindow);
    const auto second = sine(k2, amplitudePerTone, kWarmup + kWindow);
    for (std::size_t index = 0; index < x.size(); ++index)
        x[index] += second[index];
    const auto y = render(parameters, x);

    // A bin hit by both parities (m*k1+n*k2 collision) is dropped from both sets.
    std::array<int, kWindow / 2> parityOfBin{};
    for (int m = -7; m <= 7; ++m)
        for (int n = -7; n <= 7; ++n) {
            const int order = std::abs(m) + std::abs(n);
            const int bin = m * k1 + n * k2;
            if (order == 0 || order > 7 || bin <= 0 || bin >= static_cast<int>(kWindow / 2) - 64)
                continue;
            const int tag = (order % 2 == 0 ? 1 : 2) + (order >= 3 || order % 2 == 0 ? 0 : 4);
            auto& slot = parityOfBin[static_cast<std::size_t>(bin)];
            slot = (slot == 0 || slot == tag) ? tag : -1;
        }

    TwoToneResult result;
    result.fundamentalDb = toDb(0.5 * (binMagnitude(y, k1) + binMagnitude(y, k2)));
    for (int bin = 1; bin < static_cast<int>(parityOfBin.size()); ++bin) {
        const int tag = parityOfBin[static_cast<std::size_t>(bin)];
        if (tag == 1)
            result.maxEvenDb = std::max(result.maxEvenDb, toDb(binMagnitude(y, bin)));
        else if (tag == 2)
            result.maxOddHighDb = std::max(result.maxOddHighDb, toDb(binMagnitude(y, bin)));
    }
    return result;
}

void testTwoToneParity() {
    const auto yin = measureTwoTone(makeParams(1.0f, 0.0f));
    const auto yang = measureTwoTone(makeParams(0.0f, 1.0f));
    std::cout << "[twotone] yin : fund " << yin.fundamentalDb << " dB, even " << yin.maxEvenDb
              << " dB, odd3+ " << yin.maxOddHighDb << " dB\n";
    std::cout << "[twotone] yang: fund " << yang.fundamentalDb << " dB, even " << yang.maxEvenDb
              << " dB, odd3+ " << yang.maxOddHighDb << " dB\n";
    require(std::isfinite(yin.maxEvenDb) && std::isfinite(yang.maxEvenDb), "two-tone result not finite");
    require(yin.maxOddHighDb - yin.maxEvenDb > kYinTwoToneMarginDb, "YIN even intermod too close to odd products");
    require(yang.maxEvenDb - yang.maxOddHighDb > kYangTwoToneMarginDb, "YANG odd intermod too close to even products");
}

// ---- 2) sign-flip ----------------------------------------------------------

// Decaying tones with noise transients on a few onsets: not a stationary sine,
// so state memory (envelopes, grid bias, flux) is exercised.
std::vector<float> musicLikeInput() {
    const std::size_t numSamples = kWarmup + kWindow;
    std::vector<float> x(numSamples, 0.0f);
    unsigned noiseState = 12345u;
    const std::array<double, 5> noteHz = { 220.0, 330.0, 277.0, 440.0, 196.0 };
    const std::size_t noteSpacing = numSamples / noteHz.size();
    for (std::size_t note = 0; note < noteHz.size(); ++note)
        for (std::size_t index = 0; index < noteSpacing; ++index) {
            const double time = static_cast<double>(index) / kRate;
            const double decay = std::exp(-time * 6.0);
            double sample = 0.0;
            for (int partial = 1; partial <= 3; ++partial)
                sample += std::sin(2.0 * kPi * noteHz[note] * partial * time) / partial;
            noiseState = noiseState * 1664525u + 1013904223u;
            const double noise = static_cast<double>(noiseState >> 8) / 8388608.0 - 1.0;
            sample = 0.4 * decay * sample + 0.3 * std::exp(-time * 400.0) * noise;
            x[note * noteSpacing + index] = static_cast<float>(sample);
        }
    return x;
}

double rms(const std::vector<float>& signal) {
    double sum = 0.0;
    for (std::size_t index = kWarmup; index < signal.size(); ++index)
        sum += static_cast<double>(signal[index]) * signal[index];
    return std::sqrt(sum / static_cast<double>(signal.size() - kWarmup));
}

void testSignFlip() {
    const auto x = musicLikeInput();
    auto negated = x;
    for (auto& sample : negated)
        sample = -sample;

    const auto yinPos = render(makeParams(1.0f, 0.0f), x);
    const auto yinNeg = render(makeParams(1.0f, 0.0f), negated);
    std::vector<float> yinEvenPart(x.size());
    for (std::size_t index = 0; index < x.size(); ++index)
        yinEvenPart[index] = yinPos[index] + yinNeg[index]; // must be 0 for y(-x) = -y(x)
    const double yinError = rms(yinEvenPart) / rms(yinPos);

    const auto yangPos = render(makeParams(0.0f, 1.0f), x);
    const auto yangNeg = render(makeParams(0.0f, 1.0f), negated);
    std::vector<float> residualPos(x.size()), residualNeg(x.size()), residualDiff(x.size());
    for (std::size_t index = 0; index < x.size(); ++index) {
        residualPos[index] = yangPos[index] - x[index];
        residualNeg[index] = yangNeg[index] - negated[index];
        residualDiff[index] = residualNeg[index] - residualPos[index]; // must be 0 for r(-x) = r(x)
    }
    const double yangError = rms(residualDiff) / rms(residualPos);
    std::cout << "[signflip] yin rel err " << toDb(yinError) << " dB, yang residual rel err "
              << toDb(yangError) << " dB (yin rms " << rms(yinPos) << ", yang residual rms "
              << rms(residualPos) << ")\n";
    require(std::isfinite(yinError) && std::isfinite(yangError), "sign-flip error not finite");
    require(toDb(yinError) < kYinSignFlipMaxDb, "YIN output is not odd under x -> -x");
    require(toDb(yangError) < kYangSignFlipMaxDb, "YANG residual is not even under x -> -x");
}

// ---- 3) harmonic decay order -----------------------------------------------

constexpr int kFundamentalBin = 256; // 375 Hz

std::array<double, 11> harmonicsDb(const yinyeng::Parameters& parameters, float amplitude,
                                   int fundamentalBin = kFundamentalBin) {
    const auto y = render(parameters, sine(fundamentalBin, amplitude, kWarmup + kWindow));
    std::array<double, 11> db{}; // index n = harmonic n, dB re h1 (index 0 unused)
    const double fundamental = binMagnitude(y, fundamentalBin);
    for (int n = 2; n <= 10; ++n)
        db[static_cast<std::size_t>(n)] = toDb(binMagnitude(y, n * fundamentalBin) / fundamental);
    db[1] = toDb(fundamental);
    return db;
}

// Returns the first harmonic in the chain that is not below its predecessor, or 0 when the order holds.
int firstViolation(const std::array<double, 11>& db, const std::vector<int>& chain) {
    for (std::size_t index = 1; index < chain.size(); ++index)
        if (!(db[static_cast<std::size_t>(chain[index - 1])] > db[static_cast<std::size_t>(chain[index])]))
            return chain[index];
    return 0;
}

void testHarmonicDecayOrder() {
    for (const float macro : { 0.25f, 0.5f, 1.0f })
        for (const float amplitude : { 0.05f, 0.1f, 0.3f, 0.8f }) {
            const auto yin = harmonicsDb(makeParams(macro, 0.0f), amplitude);
            const auto yang = harmonicsDb(makeParams(0.0f, macro), amplitude);
            const int yinBad = firstViolation(yin, { 3, 5, 7, 9 });
            const int yangBad = firstViolation(yang, { 2, 4, 6, 8, 10 });
            std::cout << "[decay] macro " << macro << " amp " << amplitude << " yin h3/h5/h7/h9 dBc "
                      << yin[3] << " " << yin[5] << " " << yin[7] << " " << yin[9]
                      << (yinBad ? " VIOLATION at h" : " ok") << (yinBad ? std::to_string(yinBad) : "")
                      << " | yang h2/h4/h6/h8/h10 dBc " << yang[2] << " " << yang[4] << " " << yang[6] << " "
                      << yang[8] << " " << yang[10]
                      << (yangBad ? " VIOLATION at h" : " ok")
                      << (yangBad ? std::to_string(yangBad) : "") << '\n';
            // Every case now: the polynomial residual let h5 pass h3 at amp 0.8, macro >= 0.5 (h3 -29.3 / -22.4,
            // h5 -27.1 / -19.6 dBc); the arctan shaper measures -19.0 / -13.9 against -27.5 / -16.8 there.
            require(yinBad == 0, "YIN harmonics do not decay h3 > h5 > h7 > h9");
            require(yangBad == 0, "YANG harmonics do not decay h2 > h4 > h6 > h8 > h10");
            if (macro == 0.25f && amplitude == 0.1f)
                require(yin[3] - yin[5] >= 15.0, "quiet YIN odd rolloff is too shallow");
        }
}

void testHarmonicRatioBounds() {
    // YIN odd order mix opens with drive: quiet stays H3-pure, hot brings H5 in.
    const auto yinNominal = harmonicsDb(makeParams(1.0f, 0.0f), 0.3f);
    const auto yinHot = harmonicsDb(makeParams(1.0f, 0.0f), 0.8f);
    const double nominalH5 = yinNominal[5] - yinNominal[3];
    const double hotH5 = yinHot[5] - yinHot[3];
    std::cout << "[ratios] yin h5/h3 nominal " << nominalH5 << " dB, hot " << hotH5 << " dB\n";
    require(nominalH5 <= -20.0, "nominal YIN H5/H3 is too dense");
    require(hotH5 <= -9.0 && hotH5 >= -14.0, "hot YIN H5/H3 left the target window");

    // YANG upper series tilt at 1 kHz: H8/H2 and H10/H2 fall well below the old shelf.
    constexpr int kOneKilohertzBin = 683; // 1000.5 Hz
    const auto yang = harmonicsDb(makeParams(0.0f, 1.0f), 0.4f, kOneKilohertzBin);
    const double h8 = yang[8] - yang[2];
    const double h10 = yang[10] - yang[2];
    std::cout << "[ratios] yang h8/h2 " << h8 << " dB, h10/h2 " << h10 << " dB\n";
    require(h8 <= -44.0, "YANG H8/H2 upper series is not tilted enough");
    require(h10 <= -50.0, "YANG H10/H2 upper series is not tilted enough");

    auto tilt = [](float yin, float yangMacro) {
        const auto db = harmonicsDb(makeParams(yin, yangMacro), 0.4f, kOneKilohertzBin);
        auto energy = [&](std::initializer_list<int> orders) {
            double sum = 0.0;
            for (int order : orders) {
                const double amplitude = std::pow(10.0, db[static_cast<std::size_t>(order)] / 20.0);
                sum += amplitude * amplitude;
            }
            return 10.0 * std::log10(sum);
        };
        return energy({ 3, 5, 7, 9 }) - energy({ 2, 4, 6, 8, 10 });
    };
    const double centerTilt = tilt(0.5f, 0.5f);
    const double leanTilt = tilt(0.7f, 0.5f);
    std::cout << "[ratios] both 0.5/0.5 odd-even " << centerTilt << " dB, 0.7/0.5 "
              << leanTilt << " dB\n";
    require(std::abs(centerTilt) <= 3.0, "center YIN/YANG balance left the 3 dB window");
    require(leanTilt - centerTilt >= 3.0, "YIN/YANG balance tilt is not monotonic with the macros");
}

// ---- 4) weighted distortion metrics (printed, finite-checked only) ---------

double shorterThd(const std::array<double, 11>& db) {
    // Shorter 1950 weighting n^2/4 on harmonic amplitude, relative to the fundamental.
    double sum = 0.0;
    for (int n = 2; n <= 10; ++n) {
        const double amplitude = std::pow(10.0, db[static_cast<std::size_t>(n)] / 20.0);
        sum += (n * n / 4.0) * amplitude * amplitude;
    }
    return std::sqrt(sum);
}

// Approximate GedLee Gm of the static curve: sqrt(integral T''(x)^2 cos^2(pi x / 2) dx), T normalised to unit
// small-signal slope. Transfer from a slow full-scale sine, averaged per input bin. Formula unconfirmed.
double approximateGm(const yinyeng::Parameters& parameters) {
    constexpr int bins = 50;
    const auto x = sine(7, 1.0f, kWarmup + kWindow); // ~10 Hz, about 7 cycles in the window
    const auto y = render(parameters, x);
    std::array<double, bins> sum{}, count{};
    for (std::size_t index = kWarmup; index < x.size(); ++index) {
        const int slot = std::clamp(static_cast<int>((x[index] + 1.0f) * 0.5f * bins), 0, bins - 1);
        sum[static_cast<std::size_t>(slot)] += y[index];
        count[static_cast<std::size_t>(slot)] += 1.0;
    }
    std::array<double, bins> curve{};
    for (std::size_t slot = 0; slot < bins; ++slot)
        curve[slot] = count[slot] > 0.0 ? sum[slot] / count[slot] : (slot > 0 ? curve[slot - 1] : 0.0);
    const double step = 2.0 / bins;
    const double slope0 = (curve[bins / 2 + 1] - curve[bins / 2 - 2]) / (3.0 * step);
    const double norm = std::abs(slope0) > 1.0e-3 ? 1.0 / slope0 : 1.0;
    double integral = 0.0;
    for (int slot = 1; slot < bins - 1; ++slot) {
        const double xc = -1.0 + (slot + 0.5) * step;
        const double second = norm * (curve[static_cast<std::size_t>(slot + 1)] - 2.0 * curve[static_cast<std::size_t>(slot)]
                                      + curve[static_cast<std::size_t>(slot - 1)]) / (step * step);
        const double weight = std::cos(kPi * xc / 2.0);
        integral += second * second * weight * weight * step;
    }
    return std::sqrt(integral);
}

void testWeightedMetrics() {
    const std::array<std::pair<const char*, yinyeng::Parameters>, 3> cases = { {
        { "yin", makeParams(1.0f, 0.0f) },
        { "yang", makeParams(0.0f, 1.0f) },
        { "both", makeParams(1.0f, 1.0f) },
    } };
    for (const auto& [name, parameters] : cases) {
        const double thd = shorterThd(harmonicsDb(parameters, 0.3f));
        const double gm = approximateGm(parameters);
        std::cout << "[metrics] " << name << " Shorter-weighted THD " << thd << " (" << toDb(thd)
                  << " dB), approx Gm " << gm << '\n';
        require(std::isfinite(thd) && std::isfinite(gm), "weighted distortion metric not finite");
        if (std::string(name) == "yin")
            require(gm < 3.0, "YIN approx Gm rose above 3.0");
    }
}

} // namespace

int main() {
    testTwoToneParity();
    testSignFlip();
    testHarmonicDecayOrder();
    testHarmonicRatioBounds();
    testWeightedMetrics();
    std::cout << "ParityGateTests passed\n";
    return EXIT_SUCCESS;
}
