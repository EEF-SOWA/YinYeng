#include "DSP/KorenPushPull.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

double db(double v) { return 20.0 * std::log10(std::max(v, 1.0e-30)); }

// Goertzel amplitude of the component at cycles-per-sample f; exact when N f is an integer.
double amplitudeAt(const std::vector<float>& y, double f) {
    const auto coefficient = 2.0 * std::cos(2.0 * kPi * f);
    double s1 = 0.0;
    double s2 = 0.0;
    for (const auto v : y) {
        const auto s = static_cast<double>(v) + coefficient * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    const auto power = std::max(s1 * s1 + s2 * s2 - coefficient * s1 * s2, 0.0);
    return 2.0 * std::sqrt(power) / static_cast<double>(y.size());
}

// The shipped stage, replicated from HarmonicEngine.cpp for a like-for-like comparison.
struct TanhPushPull {
    static constexpr float kDrive = 1.2f;
    float lastInput = 0.0f;

    static float intervalMean(float mid, float span) {
        const auto value = std::tanh(mid);
        return value - value * (1.0f - value * value) * span * span / 12.0f;
    }
    static double logCoshHalf(double t, double c) {
        return 0.5 * (std::log(std::cosh(std::abs(t + c))) + std::log(std::cosh(std::abs(c - t))));
    }
    static float direct(float x, float bias) {
        return 0.5f * (std::tanh(kDrive * (x + bias)) - std::tanh(kDrive * (bias - x)));
    }
    float process(float x, float bias) {
        const auto x0 = lastInput;
        const auto biasShift = kDrive * bias;
        const auto span = kDrive * (x - x0);
        lastInput = x;
        if (std::abs(span) < 0.125f) {
            const auto mid = kDrive * 0.5f * (x0 + x);
            return 0.5f * (intervalMean(mid + biasShift, span) - intervalMean(biasShift - mid, span));
        }
        const auto k = static_cast<double>(kDrive);
        const auto value = (logCoshHalf(k * x, biasShift) - logCoshHalf(k * x0, biasShift))
                         / (k * (static_cast<double>(x) - static_cast<double>(x0)));
        return std::isfinite(value) ? static_cast<float>(value) : direct(x, bias);
    }
};

double exactResidual(double x, double b) {
    return 0.5 * (yinyeng::KorenPushPull::exactCurve(x + b) - yinyeng::KorenPushPull::exactCurve(b - x));
}

// Harmonic amplitudes 1..count of a static curve over one period of n samples.
template <typename Curve>
std::vector<double> staticHarmonics(Curve curve, double amplitude, int count, int n = 1024) {
    std::vector<float> y(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        y[static_cast<std::size_t>(i)] = curve(amplitude * std::sin(2.0 * kPi * i / n));
    std::vector<double> h;
    for (int k = 1; k <= count; ++k)
        h.push_back(amplitudeAt(y, static_cast<double>(k) / n));
    return h;
}

yinyeng::KorenPushPull& preparedStage() {
    static yinyeng::KorenPushPull stage;
    static const bool ready = [] { stage.prepare(); return true; }();
    (void) ready;
    return stage;
}

float processBlock(yinyeng::KorenPushPull& stage, const float* x, const float* b, float* y, int n) {
    for (int i = 0; i < n; ++i)
        y[i] = stage.process(x[i], b[i]);
    return n > 0 ? y[n - 1] : 0.0f;
}

void randomSignal(std::vector<float>& x, std::vector<float>& b, std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> input(-1.2f, 1.2f);
    std::uniform_real_distribution<float> bias(0.0f, 0.6f);
    x.resize(n);
    b.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        x[i] = input(rng);
        b[i] = bias(rng);
    }
}

void testSilenceIsExact() {
    auto stage = preparedStage();
    stage.reset();
    for (int i = 0; i < 4096; ++i)
        require(stage.process(0.0f, 0.6f * static_cast<float>(i % 7) / 7.0f) == 0.0f,
                "silence with bias produced output");
    for (int i = 0; i < 4096; ++i)
        stage.process(0.8f * std::sin(0.05f * static_cast<float>(i)), 0.3f);
    stage.process(0.0f, 0.3f);
    for (int i = 0; i < 4096; ++i)
        require(stage.process(0.0f, 0.3f - 0.0001f * static_cast<float>(i % 100)) == 0.0f,
                "silence after signal was not exactly zero after one sample");
}

void testFiniteForExtremeInput() {
    auto stage = preparedStage();
    stage.reset();
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> input(-100.0f, 100.0f);
    std::uniform_real_distribution<float> bias(0.0f, 0.6f);
    float peak = 0.0f;
    for (int i = 0; i < 200000; ++i) {
        const auto x = i % 3 == 0 ? (i % 2 == 0 ? 100.0f : -100.0f) : input(rng);
        const auto y = stage.process(x, bias(rng));
        require(std::isfinite(y), "non-finite output for input up to +-100");
        peak = std::max(peak, std::abs(y));
    }
    const auto nan = std::nanf("");
    const auto inf = INFINITY;
    for (const auto x : { nan, inf, -inf, 1.0e30f, 1.0e-40f })
        for (const auto b : { 0.0f, nan, inf, 0.3f })
            require(std::isfinite(stage.process(x, b)) && std::isfinite(stage.direct(x, b)),
                    "non-finite output for a hostile sample");
    require(peak < 4.0f, "output bound exceeded for input up to +-100");
    float enginePeak = 0.0f;
    for (int i = -1000; i <= 1000; ++i)
        for (int bi = 0; bi <= 60; ++bi)
            enginePeak = std::max(enginePeak, std::abs(stage.direct(0.001f * static_cast<float>(i), 0.01f * static_cast<float>(bi))));
    std::printf("max |y| for |x| <= 1, bias 0..0.6 (the engine range): %.4f\n", static_cast<double>(enginePeak));
    std::printf("max |y| for random input in +-100, bias 0..0.6: %.4f\n", static_cast<double>(peak));

    for (const auto level : { 0.7f, -0.7f, 100.0f, -100.0f }) {
        stage.reset();
        float first = 0.0f;
        for (int i = 0; i < 96000 * 10; ++i) {
            const auto y = stage.process(level, 0.3f);
            require(std::isfinite(y), "non-finite output on long DC");
            if (i == 1)
                first = y;
            if (i > 1)
                require(y == first, "long DC output drifted");
        }
        require(first == stage.direct(level, 0.3f), "settled DC did not equal the static curve");
    }
}

void testSampleRates() {
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        yinyeng::KorenPushPull stage;
        stage.prepare();
        // One second after a warm-up second: the first ADAA sample has no x[-1] and would read as a click.
        const auto n = static_cast<std::size_t>(rate);
        std::vector<float> y(n);
        for (std::size_t i = 0; i < 2 * n; ++i) {
            const auto x = 0.8 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / rate);
            const auto out = stage.process(static_cast<float>(x), 0.2f);
            require(std::isfinite(out), "non-finite output at a supported rate");
            if (i >= n)
                y[i - n] = out;
        }
        const auto h1 = amplitudeAt(y, 1000.0 / rate);
        const auto h3 = amplitudeAt(y, 3000.0 / rate);
        for (int k = 2; k <= 10; k += 2)
            require(db(amplitudeAt(y, 1000.0 * k / rate) / h1) < -140.0, "even harmonic at a supported rate");
        std::printf("rate %6.0f: H1 %.4f  H3 %.2f dBc\n", rate, h1, db(h3 / h1));
    }
}

void testBlockSizesAreBitIdentical() {
    std::vector<float> x;
    std::vector<float> b;
    randomSignal(x, b, 20000, 3);
    std::vector<float> reference(x.size());
    auto stage = preparedStage();
    stage.reset();
    processBlock(stage, x.data(), b.data(), reference.data(), static_cast<int>(x.size()));
    const std::vector<std::vector<int>> schedules { { 1 }, { 16 }, { 4096 }, { 1, 16, 4096, 7, 333, 1, 4096 } };
    for (const auto& schedule : schedules) {
        stage.reset();
        std::vector<float> y(x.size());
        std::size_t pos = 0;
        for (std::size_t k = 0; pos < x.size(); ++k) {
            const auto n = std::min(static_cast<std::size_t>(schedule[k % schedule.size()]), x.size() - pos);
            processBlock(stage, x.data() + pos, b.data() + pos, y.data() + pos, static_cast<int>(n));
            pos += n;
        }
        require(y == reference, "block size changed the output");
    }
}

void testResetAndCopyRestoreState() {
    std::vector<float> x;
    std::vector<float> b;
    randomSignal(x, b, 8192, 5);
    yinyeng::KorenPushPull fresh;
    fresh.prepare();
    std::vector<float> expected(x.size());
    processBlock(fresh, x.data(), b.data(), expected.data(), static_cast<int>(x.size()));

    auto used = preparedStage();
    for (int i = 0; i < 1000; ++i)
        used.process(0.9f, 0.5f);
    used.reset();
    std::vector<float> y(x.size());
    processBlock(used, x.data(), b.data(), y.data(), static_cast<int>(x.size()));
    require(y == expected, "reset did not restore the fresh state");

    auto a = preparedStage();
    a.reset();
    auto copy = preparedStage();
    processBlock(a, x.data(), b.data(), y.data(), 4000);
    copy.copyStateFrom(a);
    for (std::size_t i = 4000; i < x.size(); ++i)
        require(a.process(x[i], b[i]) == copy.process(x[i], b[i]), "copyStateFrom diverged");
}

void testParityIsOdd() {
    // Structural: S[-x] = -S[x] bit for bit under the same bias sequence.
    std::vector<float> x;
    std::vector<float> b;
    randomSignal(x, b, 50000, 11);
    auto positive = preparedStage();
    auto negative = preparedStage();
    positive.reset();
    negative.reset();
    for (std::size_t i = 0; i < x.size(); ++i) {
        require(negative.process(-x[i], b[i]) == -positive.process(x[i], b[i]), "ADAA output is not odd");
        require(negative.direct(-x[i], b[i]) == -positive.direct(x[i], b[i]), "direct output is not odd");
    }

    // Spectral: a sign-blind grid-bias follower (1.5 ms / 140 ms, depth 0.30) ripples at 2 f0.
    constexpr double rate = 96000.0;
    const auto attack = std::exp(-1000.0 / (1.5 * rate));
    const auto release = std::exp(-1000.0 / (140.0 * rate));
    auto stage = preparedStage();
    stage.reset();
    double memory = 0.0;
    std::vector<float> y(96000);
    for (int i = 0; i < 96000 * 2; ++i) {
        const auto in = 0.9 * std::sin(2.0 * kPi * 1000.0 * i / rate);
        const auto rectified = std::abs(in);
        const auto c = rectified > memory ? attack : release;
        memory = c * memory + (1.0 - c) * rectified;
        const auto out = stage.process(static_cast<float>(in), static_cast<float>(0.30 * std::min(memory, 2.0)));
        if (i >= 96000)
            y[static_cast<std::size_t>(i - 96000)] = out;
    }
    const auto h1 = amplitudeAt(y, 1000.0 / rate);
    double worstEven = -400.0;
    for (int k = 2; k <= 20; k += 2)
        worstEven = std::max(worstEven, db(amplitudeAt(y, 1000.0 * k / rate) / h1));
    require(worstEven < -140.0, "even harmonics with a rippling bias");
    require(db(amplitudeAt(y, 3000.0 / rate) / h1) > -60.0, "no third harmonic at 0.9 drive");
    std::printf("parity: worst even H2..H20 with rippling bias %.1f dBc\n", worstEven);
}

void testTableMatchesExactCurve() {
    auto stage = preparedStage();
    double worst = 0.0;
    for (int i = -500; i <= 500; ++i)
        for (const auto bias : { 0.0f, 0.15f, 0.3f, 0.6f }) {
            const auto x = static_cast<float>(i) * 0.01f;
            const auto exact = exactResidual(static_cast<double>(x), static_cast<double>(bias));
            worst = std::max(worst, std::abs(static_cast<double>(stage.direct(x, bias)) - exact));
        }
    require(worst < 1.0e-6, "table deviates from the exact Koren curve");
    std::printf("table vs exact curve: max |error| %.2e\n", worst);

    const auto gain = staticHarmonics([&](double x) { return stage.direct(static_cast<float>(x), 0.0f); }, 1.0e-3, 1)[0] / 1.0e-3;
    require(std::abs(gain - 1.2) < 1.0e-4, "small-signal gain at bias 0 is not 1.2");

    for (const auto level : { -40.0, -24.0 })
        for (const auto bias : { 0.0, 0.3 }) {
            const auto a = std::pow(10.0, level / 20.0);
            const auto table = staticHarmonics([&](double x) {
                return stage.direct(static_cast<float>(x), static_cast<float>(bias)); }, a, 3);
            const auto reference = staticHarmonics([&](double x) {
                return static_cast<float>(exactResidual(x, bias)); }, a, 3);
            const auto delta = db(table[2] / table[0]) - db(reference[2] / reference[0]);
            require(std::abs(delta) < 1.0, "low-level H3 is a table artefact");
        }
}

// Alias power of odd harmonics folded below Nyquist, against the fundamental.
struct AliasReport {
    double fundamentalDb;
    double aliasDbc;
    double worstAliasDbc;
};

template <typename Process>
AliasReport measureAliasing(Process process, double amplitude, float bias) {
    constexpr int n = 96000;
    std::vector<float> y(n);
    for (int i = -n; i < n; ++i) {
        const auto out = process(static_cast<float>(amplitude * std::sin(2.0 * kPi * 7000.0 * i / n)), bias);
        if (i >= 0)
            y[static_cast<std::size_t>(i)] = out;
    }
    const auto h1 = amplitudeAt(y, 7000.0 / n);
    double power = 0.0;
    double worst = 0.0;
    // Odd harmonics 7..47 fold onto the 21 odd-kHz bins that hold no in-band harmonic; higher orders land on the same bins.
    for (int k = 7; k <= 47; k += 2) {
        auto f = (k * 7000) % n;
        if (f > n / 2)
            f = n - f;
        const auto a = amplitudeAt(y, static_cast<double>(f) / n);
        power += a * a;
        worst = std::max(worst, a);
    }
    return { db(h1 / amplitude), db(std::sqrt(power) / h1), db(worst / h1) };
}

void testAntialiasing() {
    std::printf("\naliasing, 7 kHz sine at 96 kHz (all folded odd orders):\n");
    for (const auto level : { -6.0, 0.0, 6.0 })
        for (const auto bias : { 0.0f, 0.3f }) {
            const auto a = std::pow(10.0, level / 20.0);
            auto adaa = preparedStage();
            adaa.reset();
            auto raw = preparedStage();
            TanhPushPull tanhAdaa;
            const auto k = measureAliasing([&](float x, float b) { return adaa.process(x, b); }, a, bias);
            const auto d = measureAliasing([&](float x, float b) { return raw.direct(x, b); }, a, bias);
            const auto t = measureAliasing([&](float x, float b) { return tanhAdaa.process(x, b); }, a, bias);
            const auto td = measureAliasing([](float x, float b) { return TanhPushPull::direct(x, b); }, a, bias);
            std::printf("  %+3.0f dBFS b=%.1f  koren ADAA %7.1f (worst %7.1f)  koren direct %7.1f  tanh ADAA %7.1f  tanh direct %7.1f dBc  koren H1 droop %.2f dB\n",
                        level, static_cast<double>(bias), k.aliasDbc, k.worstAliasDbc, d.aliasDbc, t.aliasDbc, td.aliasDbc,
                        k.fundamentalDb - d.fundamentalDb);
            // ADAA-1 gains least on the lowest folded order (7 x 7 kHz lands at 47 kHz); the shipped tanh ADAA gains ~5 dB here too.
            if (level >= 0.0)
                require(k.aliasDbc < d.aliasDbc - 3.0, "ADAA does not reduce aliasing");
        }
}

void printHarmonicTables() {
    auto stage = preparedStage();
    std::printf("\nstatic harmonics, dBc (H1 as gain dB re input, floor = under the -140 dBc float floor); koren | tanh(1.2x) projection\n");
    for (const auto bias : { 0.0, 0.1, 0.2, 0.3, -0.3 })
        for (const auto level : { -40.0, -30.0, -24.0, -18.0, -12.0, -6.0, 0.0, 6.0, 12.0 }) {
            const auto a = std::pow(10.0, level / 20.0);
            const auto k = staticHarmonics([&](double x) {
                return stage.direct(static_cast<float>(x), static_cast<float>(bias)); }, a, 9);
            const auto t = staticHarmonics([&](double x) {
                return TanhPushPull::direct(static_cast<float>(x), static_cast<float>(bias)); }, a, 9);
            const auto row = [](const std::vector<double>& h, double amp) {
                constexpr double kFloor = -140.0;
                const auto order = [&](std::size_t k) { return db(h[k] / h[0]); };
                const auto show = [](double v) {
                    if (v < kFloor)
                        std::printf("  floor");
                    else
                        std::printf(" %6.1f", v);
                };
                std::printf("H1 %+6.2f H3", db(h[0] / amp));
                show(order(2));
                std::printf(" H5");
                show(order(4));
                std::printf(" H7");
                show(order(6));
                std::printf(" H9");
                show(order(8));
                // Decay: H3-H5 gap and the two-point (H7 - H3) / 2 slope per odd order, both only above the floor.
                std::printf(" | H3-H5");
                show(order(4) < kFloor ? kFloor - 1.0 : order(2) - order(4));
                std::printf(" slope");
                show(order(6) < kFloor ? kFloor - 1.0 : (order(6) - order(2)) / 2.0);
            };
            std::printf("b=%.1f %+4.0f dBFS  ", bias, level);
            row(k, a);
            std::printf("  ||  ");
            row(t, a);
            std::printf("\n");
        }
}

void printReversals() {
    auto stage = preparedStage();
    std::printf("\nodd-order reversals above -80 dBc (higher order louder than the one below), level step 0.25 dB:\n");
    int count = 0;
    for (int bi = 0; bi <= 12; ++bi) {
        const auto bias = 0.05f * static_cast<float>(bi);
        for (int pair = 0; pair < 3; ++pair) {
            double start = 0.0, depth = 0.0, at = 0.0;
            bool open = false;
            for (double level = -30.0; level <= 12.001; level += 0.25) {
                const auto a = std::pow(10.0, level / 20.0);
                const auto h = staticHarmonics([&](double x) {
                    return stage.direct(static_cast<float>(x), bias); }, a, 9, 512);
                const auto low = db(h[static_cast<std::size_t>(2 + 2 * pair)] / h[0]);
                const auto high = db(h[static_cast<std::size_t>(4 + 2 * pair)] / h[0]);
                const auto reversed = high > low && high > -80.0;
                if (reversed && !open) {
                    open = true;
                    start = level;
                    depth = 0.0;
                }
                if (reversed && high - low > depth) {
                    depth = high - low;
                    at = high;
                }
                if (open && (!reversed || level > 11.9)) {
                    open = false;
                    ++count;
                    std::printf("  b=%.2f H%d>H%d from %+6.2f to %+6.2f dBFS, worst +%.1f dB at %.1f dBc\n",
                                static_cast<double>(bias), 5 + 2 * pair, 3 + 2 * pair, start, level, depth, at);
                }
            }
        }
    }
    std::printf("  %d reversal runs\n", count);
}

void printDescribingFunctionFit() {
    auto stage = preparedStage();
    // Least squares of H1/A = c0 + c2 A^2 + c4 A^4 over A in (0, 1] at b = 0, as compTriode uses.
    const auto fit = [](auto curve) {
        double m[3][4] {};
        for (int i = 1; i <= 100; ++i) {
            const auto a = 0.01 * i;
            const auto c = staticHarmonics(curve, a, 1)[0] / a;
            const double basis[3] { 1.0, a * a, a * a * a * a };
            for (int r = 0; r < 3; ++r) {
                for (int col = 0; col < 3; ++col)
                    m[r][col] += basis[r] * basis[col];
                m[r][3] += basis[r] * c;
            }
        }
        for (int p = 0; p < 3; ++p)
            for (int r = 0; r < 3; ++r)
                if (r != p) {
                    const auto f = m[r][p] / m[p][p];
                    for (int col = 0; col < 4; ++col)
                        m[r][col] -= f * m[p][col];
                }
        std::printf("%.4f %+.4f A^2 %+.4f A^4\n", m[0][3] / m[0][0], m[1][3] / m[1][1], m[2][3] / m[2][2]);
    };
    std::printf("\ndescribing-function fit at b=0, koren: ");
    fit([&](double x) { return stage.direct(static_cast<float>(x), 0.0f); });
    std::printf("describing-function fit at b=0, tanh:  ");
    fit([](double x) { return TanhPushPull::direct(static_cast<float>(x), 0.0f); });
}

void printCpu() {
    constexpr int n = 96000 * 10;
    std::vector<float> x(n);
    std::vector<float> b(n);
    for (int i = 0; i < n; ++i) {
        x[static_cast<std::size_t>(i)] = static_cast<float>(0.8 * std::sin(2.0 * kPi * 441.0 * i / 96000.0));
        b[static_cast<std::size_t>(i)] = static_cast<float>(0.15 + 0.1 * std::sin(2.0 * kPi * 3.0 * i / 96000.0));
    }
    const auto time = [&](auto process) {
        double best = 1.0e30;
        double sum = 0.0;
        for (int run = 0; run < 3; ++run) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
                sum += static_cast<double>(process(x[static_cast<std::size_t>(i)], b[static_cast<std::size_t>(i)]));
            const auto t1 = std::chrono::steady_clock::now();
            best = std::min(best, std::chrono::duration<double, std::nano>(t1 - t0).count() / n);
        }
        return std::pair { best, sum };
    };
    auto stage = preparedStage();
    stage.reset();
    TanhPushPull tanhStage;
    const auto k = time([&](float in, float bias) { return stage.process(in, bias); });
    const auto t = time([&](float in, float bias) { return tanhStage.process(in, bias); });
    const auto t0 = std::chrono::steady_clock::now();
    yinyeng::KorenPushPull fresh;
    fresh.prepare();
    const auto t1 = std::chrono::steady_clock::now();
    std::printf("\ncpu, 10 s at 96 kHz: koren ADAA %.2f ns/sample, shipped tanh ADAA %.2f ns/sample (checksums %.3f %.3f); prepare() %.2f ms\n",
                k.first, t.first, k.second, t.second, std::chrono::duration<double, std::milli>(t1 - t0).count());
}
} // namespace

int main() {
    testSilenceIsExact();
    testFiniteForExtremeInput();
    testSampleRates();
    testBlockSizesAreBitIdentical();
    testResetAndCopyRestoreState();
    testParityIsOdd();
    testTableMatchesExactCurve();
    testAntialiasing();
    printHarmonicTables();
    printReversals();
    printDescribingFunctionFit();
    printCpu();
    std::cout << "KorenPushPull tests passed\n";
    return EXIT_SUCCESS;
}
