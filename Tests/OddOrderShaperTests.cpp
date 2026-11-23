#include "DSP/OddOrderShaper.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxOrder = 11;
// Every odd order of a 1 kHz tone below 48 kHz: the n^2 weight needs the whole series.
constexpr int kShorterOrder = 47;
// Float output resolves about -140 dBc; harmonics below it are noise, not shape.
constexpr double kFloor = 1.0e-7;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

double dB(double ratio) {
    return 20.0 * std::log10(std::max(ratio, 1.0e-30));
}

// The documented law, pinned here so a voicing change has to touch the test.
double curvature(double envelope) {
    const auto e2 = envelope * envelope;
    return 0.5 * kPi * (1.0 + e2 / (e2 + 1.0));
}

// 2/80 ms one-pole on |x|, the shape of the engine's program envelope (reads under a sine peak).
std::vector<float> follow(const std::vector<float>& x, double fs) {
    const auto attack = std::exp(-1.0 / (0.002 * fs));
    const auto release = std::exp(-1.0 / (0.080 * fs));
    std::vector<float> env(x.size());
    double e = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const auto r = std::abs(static_cast<double>(x[i]));
        const auto c = r > e ? attack : release;
        e = c * e + (1.0 - c) * r;
        env[i] = static_cast<float>(e);
    }
    return env;
}

std::vector<float> sine(double amplitude, double freq, double fs, std::size_t n) {
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * kPi * freq * static_cast<double>(i) / fs));
    return x;
}

std::vector<float> render(const std::vector<float>& x, const std::vector<float>& env, bool antialias,
                          double fs = 96000.0) {
    yinyeng::OddOrderShaper shaper;
    shaper.prepare(fs);
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        y[i] = shaper.process(x[i], env[i], antialias);
    return y;
}

// Single-bin DFT amplitude over [start, start + n); bins are exact when n spans whole cycles.
double bin(const std::vector<float>& y, std::size_t start, std::size_t n, double freq, double fs) {
    const auto w = 2.0 * kPi * freq / fs;
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto p = w * static_cast<double>(i);
        re += static_cast<double>(y[start + i]) * std::cos(p);
        im += static_cast<double>(y[start + i]) * std::sin(p);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

struct Harmonics {
    double h[kShorterOrder + 1] {};
};

enum class Env { Static, Follower };

// Steady-state harmonic amplitudes of a sine through the shaper.
Harmonics measure(double levelDb, double freq, double fs, Env mode, bool antialias = true,
                  int orders = kMaxOrder) {
    const auto a = std::pow(10.0, levelDb / 20.0);
    const auto window = static_cast<std::size_t>(fs / 5.0);
    const auto settle = mode == Env::Follower ? static_cast<std::size_t>(fs * 0.6) : std::size_t { 64 };
    const auto x = sine(a, freq, fs, settle + window);
    const auto env = mode == Env::Follower ? follow(x, fs)
                                           : std::vector<float>(x.size(), static_cast<float>(a));
    const auto y = render(x, env, antialias, fs);
    Harmonics m;
    for (int n = 1; n <= orders; ++n)
        m.h[n] = bin(y, settle, window, freq * n, fs);
    return m;
}

// Shorter (BBC 1950): THD with each order weighted by n^2/4, in dB re the fundamental.
double shorter(const Harmonics& m) {
    double sum = 0.0;
    for (int n = 2; n <= kShorterOrder; ++n)
        sum += 0.25 * n * n * m.h[n] * m.h[n];
    return dB(std::sqrt(sum) / m.h[1]);
}

void printTable(const char* title, double freq, double fs, Env mode) {
    std::printf("\n%s\n  level  | H3 dBc  H5 dBc  H7 dBc  H9 dBc | slope dB/order | Shorter dB | H2 dBc\n", title);
    for (double level : { -40.0, -30.0, -20.0, -12.0, -6.0, 0.0, 6.0, 12.0 }) {
        const auto m = measure(level, freq, fs, mode, true, kShorterOrder);
        std::printf("  %+5.0f  |", level);
        int last = 3;
        for (int n = 3; n <= 9; n += 2) {
            const auto r = m.h[n] / m.h[1];
            if (r > kFloor) {
                std::printf(" %7.1f", dB(r));
                last = n;
            } else {
                std::printf("   <-140");
            }
        }
        // Slope over the orders above the float floor only.
        if (last > 3)
            std::printf(" | %8.1f       |", dB(m.h[last] / m.h[3]) / ((last - 3) / 2));
        else
            std::printf(" |      n/a       |");
        std::printf(" %8.1f   |  <-140\n", shorter(m));
        require(m.h[2] < kFloor * m.h[1], "even harmonic in the table");
    }
}

void testSilenceStaysExactlySilent() {
    yinyeng::OddOrderShaper shaper;
    shaper.prepare(96000.0);
    for (int i = 0; i < 4096; ++i) {
        require(shaper.process(0.0f, 0.0f) == 0.0f, "fresh silence produced output");
        require(shaper.process(0.0f, 0.7f) == 0.0f, "silence under a held envelope produced output");
    }
    const auto x = sine(4.0, 440.0, 96000.0, 96000);
    for (std::size_t i = 0; i < x.size(); ++i)
        shaper.process(x[i], 4.0f);
    shaper.process(0.0f, 4.0f);  // the one-sample ADAA tail
    for (int i = 0; i < 96000; ++i)
        require(shaper.process(0.0f, 4.0f * std::exp(-static_cast<float>(i) / 7680.0f)) == 0.0f,
                "silence after a loud passage did not return to exact zero");
    require(shaper.process(1.0e-35f, 1.0f) == 0.0f, "denormal-range input was not flushed");
}

void testFiniteAndBoundedForHotInputs() {
    yinyeng::OddOrderShaper shaper;
    shaper.prepare(96000.0);
    std::uint32_t seed = 12345u;
    for (const float env : { 0.0f, -1.0f, 1.0f, 100.0f, 1.0e6f }) {
        for (int i = 0; i < 48000; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const auto x = (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * 100.0f;
            const auto y = shaper.process(x, env);
            require(std::isfinite(y) && std::abs(y) <= 1.0f, "hot noise output not finite or above 1");
        }
        for (int i = 0; i < 4800; ++i) {
            const auto y = shaper.process((i & 1) ? 100.0f : -100.0f, env);
            require(std::isfinite(y) && std::abs(y) <= 1.0f, "full-scale alternation not bounded");
        }
    }
    for (const float dc : { 100.0f, -100.0f, 1.0e-3f, 3.0e38f }) {
        shaper.reset();
        float first = 0.0f;
        for (int i = 0; i < 960000; ++i) {
            const auto y = shaper.process(dc, std::abs(dc));
            require(std::isfinite(y) && std::abs(y) <= 1.0f, "long DC output not finite or above 1");
            if (i == 1)
                first = y;
            if (i > 1)
                require(y == first, "long DC output drifted");
        }
    }
}

void testRateInvariance() {
    const auto reference = measure(0.0, 1000.0, 96000.0, Env::Static, false);
    for (const double fs : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        yinyeng::OddOrderShaper shaper;
        shaper.prepare(fs);
        require(shaper.process(0.0f, 0.0f) == 0.0f, "prepare did not leave a fresh state");
        const auto direct = measure(0.0, 1000.0, fs, Env::Static, false);
        const auto adaa = measure(0.0, 1000.0, fs, Env::Static, true);
        for (int n = 3; n <= 7; n += 2) {
            require(std::abs(dB(direct.h[n] / direct.h[1]) - dB(reference.h[n] / reference.h[1])) < 0.01,
                    "direct curve changed with sample rate");
            // ADAA-1 droop is cos(pi f / fs) per order: 0.4 dB at H7, 44.1 kHz.
            require(std::abs(dB(adaa.h[n] / adaa.h[1]) - dB(direct.h[n] / direct.h[1])) < 0.6,
                    "ADAA moved a harmonic by more than its droop");
        }
    }
}

void testBlockSizesAreBitIdentical() {
    const double fs = 96000.0;
    auto x = sine(2.0, 97.0, fs, 40000);
    const auto y2 = sine(0.5, 3311.0, fs, x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] += y2[i];
    const auto env = follow(x, fs);
    const auto count = static_cast<int>(x.size());
    std::vector<float> reference(x.size());
    yinyeng::OddOrderShaper shaper;
    shaper.prepare(fs);
    shaper.processBlock(x.data(), env.data(), reference.data(), count);

    const std::vector<std::vector<int>> plans { { 1 }, { 16 }, { 4096 }, { 1, 16, 4096, 7, 333, 0, 2048 } };
    for (const auto& plan : plans) {
        shaper.prepare(fs);
        std::vector<float> out(x.size());
        int pos = 0;
        for (std::size_t k = 0; pos < count; ++k) {
            const auto n = std::min(plan[k % plan.size()], count - pos);
            shaper.processBlock(x.data() + pos, env.data() + pos, out.data() + pos, n);
            pos += n;
        }
        require(out == reference, "block size changed the output");
    }
    std::vector<float> again(x.size());
    shaper.reset();
    shaper.processBlock(x.data(), env.data(), again.data(), count);
    require(again == reference, "reset did not restore the fresh state");

    yinyeng::OddOrderShaper copy;
    shaper.prepare(fs);
    shaper.processBlock(x.data(), env.data(), again.data(), 1000);
    copy.copyStateFrom(shaper);
    copy.processBlock(x.data() + 1000, env.data() + 1000, again.data() + 1000, count - 1000);
    require(again == reference, "copyStateFrom did not continue the stream bit-identically");
}

void testSignFlipIsBitExact() {
    yinyeng::OddOrderShaper plus;
    yinyeng::OddOrderShaper minus;
    plus.prepare(96000.0);
    minus.prepare(96000.0);
    std::uint32_t seed = 777u;
    for (int i = 0; i < 200000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const auto x = (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * ((i / 1000) % 7 == 0 ? 50.0f : 1.5f);
        const auto env = 2.0f * std::abs(std::sin(0.001f * static_cast<float>(i)));
        const bool antialias = (i / 5000) % 4 != 3;
        require(plus.process(x, env, antialias) == -minus.process(-x, env, antialias),
                "output is not exactly odd in the input");
    }
}

// Every level: h3 > h5 > h7 > h9, each order's dBc never falls as level rises, no even orders.
void checkSweep(double freq, Env mode, const char* what) {
    double previous[kMaxOrder + 1] {};
    for (double level = -40.0; level <= 12.0 + 1.0e-9; level += 0.5) {
        const auto m = measure(level, freq, 96000.0, mode);
        for (int n = 3; n <= 7; n += 2)
            if (m.h[n] > kFloor * m.h[1])
                require(m.h[n + 2] < m.h[n], what);
        for (int n = 3; n <= 9; n += 2) {
            const auto r = m.h[n] / m.h[1];
            if (r > 10.0 * kFloor)
                require(r > previous[n] * 0.994, what);  // 0.05 dB tolerance
            previous[n] = r;
        }
        for (int n = 2; n <= 10; n += 2)
            require(m.h[n] < 1.0e-6 * m.h[1], "even harmonic above -120 dBc");
    }
}

void testOrderingAndNoNulls() {
    checkSweep(1000.0, Env::Static, "static-envelope sweep broke ordering or nulled");
    checkSweep(100.0, Env::Follower, "follower sweep (100 Hz) broke ordering or nulled");
    checkSweep(55.0, Env::Follower, "follower sweep (55 Hz) broke ordering or nulled");
}

// b_n = 2 rho^n / (n g), rho = (sqrt(1 + (g a)^2) - 1) / (g a).
void testMatchesClosedForm() {
    for (double level : { -20.0, -6.0, 0.0, 6.0, 12.0 }) {
        const auto a = std::pow(10.0, level / 20.0);
        const auto g = curvature(a);
        const auto ga = g * a;
        const auto rho = (std::sqrt(1.0 + ga * ga) - 1.0) / ga;
        const auto m = measure(level, 1000.0, 96000.0, Env::Static, false);
        for (int n = 1; n <= 9; n += 2) {
            const auto expected = 2.0 * std::pow(rho, n) / (n * g);
            if (expected > 1.0e-6)
                require(std::abs(dB(m.h[n] / expected)) < 0.01, "harmonics differ from the closed form");
        }
        // Shorter sum collapses to rho^2 / (2 sqrt(1 - rho^4)).
        const auto full = measure(level, 1000.0, 96000.0, Env::Static, false, kShorterOrder);
        const auto r4 = std::pow(rho, 4);
        if (level >= -6.0)
            require(std::abs(shorter(full) - dB(rho * rho / (2.0 * std::sqrt(1.0 - r4)))) < 0.05,
                    "Shorter score differs from the closed form");
    }
}

// Folded energy of a 7 kHz sine at 96 kHz: every odd order up to 399 that lands off a true harmonic.
double aliasDbc(double levelDb, bool antialias, double& worst) {
    const double fs = 96000.0;
    const double f0 = 7000.0;
    const auto a = std::pow(10.0, levelDb / 20.0);
    const auto start = std::size_t { 4800 };
    const auto n = static_cast<std::size_t>(fs);
    const auto x = sine(a, f0, fs, start + n);
    const auto y = render(x, std::vector<float>(x.size(), static_cast<float>(a)), antialias);
    const auto h1 = bin(y, start, n, f0, fs);
    std::vector<double> seen;
    double power = 0.0;
    worst = 0.0;
    for (int k = 1; k < 400; k += 2) {
        auto f = std::fmod(f0 * k, fs);
        if (f > 0.5 * fs)
            f = fs - f;
        const auto harmonic = std::fmod(f, f0) == 0.0 && static_cast<int>(f / f0) % 2 == 1;
        if (harmonic || std::find(seen.begin(), seen.end(), f) != seen.end())
            continue;
        seen.push_back(f);
        const auto amp = bin(y, start, n, f, fs) / h1;
        power += amp * amp;
        worst = std::max(worst, amp);
    }
    worst = dB(worst);
    return 10.0 * std::log10(std::max(power, 1.0e-60));
}

void reportAndCheckAliasing() {
    std::printf("\nAliasing, 7 kHz sine at 96 kHz, static envelope (total folded power / worst alias, dBc)\n");
    for (double level : { -6.0, 0.0, 6.0, 12.0 }) {
        double worstAdaa = 0.0;
        double worstNaive = 0.0;
        const auto adaa = aliasDbc(level, true, worstAdaa);
        const auto naive = aliasDbc(level, false, worstNaive);
        std::printf("  %+5.0f dBFS  ADAA %7.1f / %7.1f   naive %7.1f / %7.1f   gain %5.1f dB\n", level, adaa,
                    worstAdaa, naive, worstNaive, naive - adaa);
        if (level >= 0.0)
            // The first fold (H7 at 49 kHz) sits where the ADAA-1 kernel sinc(f / fs) is only -4 dB.
            require(naive - adaa > 4.0, "ADAA did not lower folded energy by 4 dB");
    }
}

void reportCpu() {
    const double fs = 96000.0;
    const auto n = static_cast<std::size_t>(fs * 10.0);
    auto x = sine(1.0, 220.0, fs, n);
    const auto y2 = sine(0.3, 1870.0, fs, n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] += y2[i];
    const auto env = follow(x, fs);
    std::vector<float> out(n);
    for (const bool antialias : { true, false }) {
        double best = 1.0e30;
        double sink = 0.0;
        for (int run = 0; run < 3; ++run) {
            yinyeng::OddOrderShaper shaper;
            shaper.prepare(fs);
            const auto t0 = std::chrono::steady_clock::now();
            for (std::size_t i = 0; i < n; ++i)
                out[i] = shaper.process(x[i], env[i], antialias);
            const auto t1 = std::chrono::steady_clock::now();
            best = std::min(best, std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(n));
            sink += static_cast<double>(out[n / 3]);
        }
        std::printf("CPU %s: %.1f ns/sample (10 s at 96 kHz, best of 3, sink %.3f)\n",
                    antialias ? "ADAA " : "naive", best, sink);
    }
}
} // namespace

int main() {
    testSilenceStaysExactlySilent();
    testFiniteAndBoundedForHotInputs();
    testRateInvariance();
    testBlockSizesAreBitIdentical();
    testSignFlipIsBitExact();
    testMatchesClosedForm();
    testOrderingAndNoNulls();
    printTable("Static envelope = peak, 1 kHz at 96 kHz, ADAA", 1000.0, 96000.0, Env::Static);
    printTable("2/80 ms follower envelope, 100 Hz at 96 kHz, ADAA", 100.0, 96000.0, Env::Follower);
    reportAndCheckAliasing();
    reportCpu();
    std::printf("\nOddOrderShaper tests passed\n");
    return 0;
}
