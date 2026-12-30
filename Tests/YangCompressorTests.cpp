#include "DSP/YangCompressor.h"
#include "support/Require.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
const double kRates[] = { 44100.0, 48000.0, 96000.0, 192000.0, 384000.0 };

double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-30)); }
float dbToPeak(double db) { return static_cast<float>(std::pow(10.0, db / 20.0)); }
std::size_t samples(double rate, double seconds) { return static_cast<std::size_t>(rate * seconds); }

float sine(double peak, double frequency, double rate, std::size_t n) {
    return static_cast<float>(peak * std::sin(2.0 * kPi * frequency * static_cast<double>(n) / rate));
}

float evenResidual(float x) { return 1.5f * x * x + 0.5f * x * x * x * x; }

// Magnitude of the bin at frequency over an integer number of cycles, as a peak amplitude.
double goertzel(const std::vector<float>& signal, double frequency, double rate) {
    const auto coefficient = 2.0 * std::cos(2.0 * kPi * frequency / rate);
    double s1 = 0.0, s2 = 0.0;
    for (const auto value : signal) {
        const auto s0 = static_cast<double>(value) + coefficient * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const auto power = s1 * s1 + s2 * s2 - coefficient * s1 * s2;
    return 2.0 * std::sqrt(std::max(power, 0.0)) / static_cast<double>(signal.size());
}

// Deterministic program material: decaying bursts, a sine bed and noise.
std::vector<float> program(double rate, double seconds) {
    std::vector<float> signal(samples(rate, seconds));
    std::uint32_t seed = 0x1234567u;
    for (std::size_t n = 0; n < signal.size(); ++n) {
        seed = seed * 1664525u + 1013904223u;
        const auto noise = static_cast<double>(seed >> 8) / 8388608.0 - 1.0;
        const auto t = static_cast<double>(n) / rate;
        const auto burst = std::exp(-std::fmod(t, 0.37) / 0.08);
        signal[n] = static_cast<float>(0.9 * burst * std::sin(2.0 * kPi * 70.0 * t)
                                       + 0.2 * std::sin(2.0 * kPi * 440.0 * t) + 0.05 * noise);
    }
    return signal;
}

void processBlock(yinyeng::YangCompressor& compressor, const float* input, float* gains, std::size_t count) {
    for (std::size_t n = 0; n < count; ++n)
        gains[n] = compressor.nextGain(input[n]);
}

std::vector<float> run(yinyeng::YangCompressor& compressor, const std::vector<float>& input) {
    std::vector<float> gains(input.size());
    processBlock(compressor, input.data(), gains.data(), input.size());
    return gains;
}

struct Settled {
    double meanDb;
    double rippleDb;
};

Settled settle(double rate, double frequency, double peak) {
    constexpr double settleSeconds = 8.0, measureSeconds = 1.0;
    yinyeng::YangCompressor compressor;
    compressor.prepare(rate);
    const auto settleCount = samples(rate, settleSeconds);
    for (std::size_t n = 0; n < settleCount; ++n)
        compressor.nextGain(sine(peak, frequency, rate, n));
    double low = 1.0e9, high = -1.0e9, sum = 0.0;
    const auto measureCount = samples(rate, measureSeconds);
    for (std::size_t n = 0; n < measureCount; ++n) {
        const auto db = toDb(compressor.nextGain(sine(peak, frequency, rate, settleCount + n)));
        low = std::min(low, db);
        high = std::max(high, db);
        sum += db;
    }
    return { sum / static_cast<double>(measureCount), high - low };
}

struct Release {
    double halfMs;
    double ninetyMs;
};

// Recovery after a 1 kHz 0 dBFS burst of burstSeconds, in GR-dB fractions of the value at stop.
Release release(double rate, double burstSeconds) {
    yinyeng::YangCompressor compressor;
    compressor.prepare(rate);
    const auto burstCount = samples(rate, burstSeconds);
    for (std::size_t n = 0; n < burstCount; ++n)
        compressor.nextGain(sine(1.0, 1000.0, rate, n));
    const auto startDb = -toDb(compressor.currentGain());
    double halfMs = -1.0, ninetyMs = -1.0;
    for (std::size_t n = 0; n < samples(rate, 20.0) && ninetyMs < 0.0; ++n) {
        const auto reduction = -toDb(compressor.nextGain(0.0f));
        const auto ms = 1000.0 * static_cast<double>(n + 1) / rate;
        if (halfMs < 0.0 && reduction <= 0.5 * startDb)
            halfMs = ms;
        if (reduction <= 0.1 * startDb)
            ninetyMs = ms;
    }
    return { halfMs, ninetyMs };
}

void testParity() {
    const auto rate = 48000.0;
    const auto input = program(rate, 4.0);
    std::vector<float> inverted(input.size());
    std::transform(input.begin(), input.end(), inverted.begin(), [](float x) { return -x; });
    yinyeng::YangCompressor positive, negative;
    positive.prepare(rate);
    negative.prepare(rate);
    require(run(positive, input) == run(negative, inverted), "gain differs between x and -x");

    // A half-wave antisymmetric 100 Hz sine, so the gained residual must hold no odd bin.
    constexpr std::size_t kHalfPeriod = 240;
    std::vector<float> halfWave(kHalfPeriod);
    for (std::size_t n = 0; n < kHalfPeriod; ++n)
        halfWave[n] = sine(0.5, 100.0, rate, n);
    yinyeng::YangCompressor compressor;
    compressor.prepare(rate);
    std::vector<float> gained;
    const auto total = samples(rate, 4.0);
    for (std::size_t n = 0; n < total; ++n) {
        const auto value = halfWave[n % kHalfPeriod];
        const auto x = (n / kHalfPeriod) % 2 == 0 ? value : -value;
        const auto gain = compressor.nextGain(x);
        if (n >= total - samples(rate, 1.0))
            gained.push_back(gain * evenResidual(x));
    }
    const auto h2 = goertzel(gained, 200.0, rate);
    for (const auto harmonic : { 1.0, 3.0, 5.0, 7.0 })
        require(toDb(goertzel(gained, 100.0 * harmonic, rate) / h2) < -100.0,
                "gained even residual leaked an odd harmonic");
}

void testSilenceIsExact() {
    const auto rate = 48000.0;
    yinyeng::YangCompressor fresh;
    fresh.prepare(rate);
    for (std::size_t n = 0; n < samples(rate, 1.0); ++n)
        require(fresh.nextGain(0.0f) == 1.0f, "fresh compressor is not exactly unity on silence");

    yinyeng::YangCompressor used;
    used.prepare(rate);
    for (std::size_t n = 0; n < samples(rate, 3.0); ++n)
        used.nextGain(sine(4.0, 1000.0, rate, n));
    // Slow release 1.6 s: depth 0.6 reaches the 1e-9 flush in ln(6e8) * 1.6 s = 33 s.
    std::size_t unityAt = 0;
    for (std::size_t n = 0; n < samples(rate, 40.0); ++n) {
        const auto gain = used.nextGain(0.0f);
        require(gain * evenResidual(0.0f) == 0.0f, "silence did not give exact silence");
        if (gain != 1.0f)
            unityAt = n + 1;
    }
    require(static_cast<double>(unityAt) / rate < 33.0, "gain did not return to exactly 1.0 in time");
    const auto probe = program(rate, 2.0);
    yinyeng::YangCompressor reference;
    reference.prepare(rate);
    require(run(used, probe) == run(reference, probe), "decayed state is not bit-identical to fresh");
    std::cout << "silence: gain back to exactly 1.0f after " << static_cast<double>(unityAt) / rate << " s\n";
}

void testFiniteAndBounded() {
    const auto floorGain = static_cast<float>(std::pow(10.0, -8.0 / 20.0)) - 1.0e-6f;
    for (const auto rate : kRates) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        std::uint32_t seed = 7u;
        const auto check = [&](float x) {
            const auto gain = compressor.nextGain(x);
            require(std::isfinite(gain) && gain <= 1.0f && gain >= floorGain, "gain left [depth, 1]");
        };
        for (std::size_t n = 0; n < samples(rate, 1.0); ++n) {
            seed = seed * 1664525u + 1013904223u;
            check(static_cast<float>(static_cast<double>(seed >> 8) / 8388608.0 - 1.0) * 100.0f);
        }
        for (std::size_t n = 0; n < samples(rate, 1.0); ++n)
            check(n % 2 == 0 ? 100.0f : -100.0f);
        for (std::size_t n = 0; n < samples(rate, 10.0); ++n)
            check(-100.0f);
        for (std::size_t n = 0; n < samples(rate, 2.0); ++n)
            check(1.0e-3f);
        for (const auto hostile : { std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 3.0e38f })
            check(hostile);
        for (std::size_t n = 0; n < samples(rate, 1.0); ++n)
            check(0.0f);
    }
    // Long DC settles like the equal-power sine (peak sqrt 2) with no drift.
    const auto expected = yinyeng::YangCompressor::staticGain(std::sqrt(2.0f));
    for (const auto dc : { 1.0f, -1.0f }) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(48000.0);
        for (std::size_t n = 0; n < samples(48000.0, 10.0); ++n)
            compressor.nextGain(dc);
        const auto settled = compressor.currentGain();
        for (std::size_t n = 0; n < samples(48000.0, 1.0); ++n)
            require(compressor.nextGain(dc) == settled, "long DC did not settle to a constant gain");
        require(std::abs(settled - expected) < 1.0e-5f, "long DC missed the static curve");
    }
}

void testRatesAgree() {
    double referenceDb = 0.0, referenceRelease = 0.0;
    for (const auto rate : kRates) {
        const auto settled = settle(rate, 1000.0, 1.0);
        const auto expected = toDb(yinyeng::YangCompressor::staticGain(1.0f));
        require(std::abs(settled.meanDb - expected) < 0.05, "settled gain misses the static curve");
        const auto recovery = release(rate, 3.0);
        if (rate == kRates[0]) {
            referenceDb = settled.meanDb;
            referenceRelease = recovery.ninetyMs;
        }
        require(std::abs(settled.meanDb - referenceDb) < 0.01, "static gain depends on the sample rate");
        require(std::abs(recovery.ninetyMs / referenceRelease - 1.0) < 0.01, "release time depends on the sample rate");
    }
}

void testBlockSizesAndReset() {
    const auto rate = 48000.0;
    const auto input = program(rate, 3.0);
    yinyeng::YangCompressor oneShot;
    oneShot.prepare(rate);
    const auto expected = run(oneShot, input);

    const auto chunked = [&](const std::vector<std::size_t>& sizes) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        std::vector<float> gains(input.size());
        std::size_t position = 0, index = 0;
        while (position < input.size()) {
            const auto count = std::min(sizes[index++ % sizes.size()], input.size() - position);
            processBlock(compressor, input.data() + position, gains.data() + position, count);
            position += count;
        }
        return gains;
    };
    for (const std::vector<std::size_t>& sizes : { std::vector<std::size_t> { 1 }, { 16 }, { 4096 }, { 16, 4096, 1, 513, 7 } })
        require(chunked(sizes) == expected, "block size changed the gain sequence");

    yinyeng::YangCompressor reused;
    reused.prepare(rate);
    run(reused, input);
    reused.reset();
    require(run(reused, input) == expected, "reset() did not restore the fresh state");

    yinyeng::YangCompressor source, copy;
    source.prepare(rate);
    copy.prepare(rate);
    run(source, input);
    copy.copyStateFrom(source);
    require(run(copy, input) == run(source, input), "copyStateFrom() did not carry the state");
}

void testRipple() {
    double worst = 0.0;
    std::cout << "ripple 100 Hz (dB p-p):";
    for (const auto rate : { 48000.0, 96000.0 }) {
        for (double level = -30.0; level <= 12.0; level += 3.0) {
            const auto ripple = settle(rate, 100.0, dbToPeak(level)).rippleDb;
            worst = std::max(worst, ripple);
            if (rate == 48000.0)
                std::cout << ' ' << level << ':' << std::setprecision(3) << ripple;
        }
    }
    std::cout << " worst " << worst << '\n';
    require(worst < 0.2, "gain ripples on a steady 100 Hz sine");
    double worst40 = 0.0, worst20 = 0.0;
    for (double level = -30.0; level <= 12.0; level += 3.0) {
        worst40 = std::max(worst40, settle(48000.0, 40.0, dbToPeak(level)).rippleDb);
        worst20 = std::max(worst20, settle(48000.0, 20.0, dbToPeak(level)).rippleDb);
    }
    std::cout << "ripple worst 40 Hz " << worst40 << " dB p-p, 20 Hz " << worst20 << " dB p-p\n";
}

void testStaticCurve() {
    std::cout << "static curve (sine peak dBFS : gain dB measured / closed form):";
    double previous = 1.0;
    for (double level = -40.0; level <= 12.0; level += 4.0) {
        const auto measured = settle(48000.0, 1000.0, dbToPeak(level)).meanDb;
        const auto expected = toDb(yinyeng::YangCompressor::staticGain(dbToPeak(level)));
        std::cout << "\n  " << std::setw(4) << level << " : " << std::fixed << std::setprecision(2)
                  << measured << " / " << expected << std::defaultfloat;
        require(std::abs(measured - expected) < 0.05, "static curve misses its closed form");
        require(measured <= previous + 1.0e-9, "static curve is not monotone");
        previous = measured;
        if (level == -40.0)
            require(measured > -0.1, "static curve is not near unity at -40 dBFS");
        require(measured > -8.0, "static curve exceeded its depth");
    }
    std::cout << '\n';
}

void testAttackAndRelease() {
    const auto rate = 48000.0;
    for (const auto level : { 0.0, -12.0 }) {
        const auto peak = dbToPeak(level);
        const auto finalDb = -toDb(yinyeng::YangCompressor::staticGain(peak));
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        double t63 = -1.0, t90 = -1.0;
        for (std::size_t n = 0; n < samples(rate, 2.0) && t90 < 0.0; ++n) {
            const auto reduction = -toDb(compressor.nextGain(sine(peak, 1000.0, rate, n)));
            const auto ms = 1000.0 * static_cast<double>(n + 1) / rate;
            if (t63 < 0.0 && reduction >= 0.63 * finalDb)
                t63 = ms;
            if (reduction >= 0.9 * finalDb)
                t90 = ms;
        }
        require(t90 > 0.0 && t90 < 100.0, "attack did not reach 90% within 100 ms");
        std::cout << "attack " << level << " dBFS: 63% " << t63 << " ms, 90% " << t90 << " ms\n";
    }
    const auto burst = release(rate, 0.05);
    const auto held = release(rate, 4.0);
    std::cout << "release after 50 ms burst: 50% " << burst.halfMs << " ms, 90% " << burst.ninetyMs
              << " ms; after 4 s: 50% " << held.halfMs << " ms, 90% " << held.ninetyMs << " ms\n";
    require(burst.halfMs > 0.0 && held.ninetyMs > 0.0, "release never recovered");
    require(held.halfMs > 4.0 * burst.halfMs, "release is not program dependent");
    require(held.ninetyMs < 6000.0, "sustained release too slow");
}

void testKick() {
    const auto rate = 48000.0;
    for (const auto peak : { 1.0, 2.0 }) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        const auto floorGain = yinyeng::YangCompressor::staticGain(static_cast<float>(peak));
        const auto period = samples(rate, 0.5);
        double previousDb = 0.0, worstStep = 0.0, worstUndershoot = 0.0, minDb = 0.0;
        double firstPeakIn[2] = {}, firstPeakOut[2] = {}, bodyPeakIn[2] = {}, bodyPeakOut[2] = {};
        for (std::size_t hit = 0; hit < 8; ++hit) {
            double phase = 0.0, hitMin = 0.0, recoveredMax = -1.0e9;
            bool pastMin = false;
            for (std::size_t n = 0; n < period; ++n) {
                const auto t = static_cast<double>(n) / rate;
                phase += 2.0 * kPi * (50.0 + 100.0 * std::exp(-t / 0.03)) / rate;
                const auto x = static_cast<float>(t < 0.4 ? peak * std::exp(-t / 0.15) * std::sin(phase) : 0.0);
                const auto gain = compressor.nextGain(x);
                require(gain <= 1.0f && gain >= floorGain, "kick reduction exceeded the static curve");
                const auto db = toDb(gain);
                worstStep = std::max(worstStep, std::abs(db - previousDb));
                previousDb = db;
                if (db < hitMin) {
                    hitMin = db;
                } else if (n > samples(rate, 0.1)) {
                    pastMin = true;
                }
                if (pastMin) {
                    recoveredMax = std::max(recoveredMax, db);
                    worstUndershoot = std::max(worstUndershoot, recoveredMax - db);
                }
                minDb = std::min(minDb, db);
                const auto residual = std::abs(static_cast<double>(evenResidual(x)));
                // Hit 0 is an isolated kick from rest; hit 7 rides a slow cell charged by the earlier hits.
                const auto slot = hit == 0 ? 0u : 1u;
                if ((hit == 0 || hit == 7) && t < 0.01) {
                    firstPeakIn[slot] = std::max(firstPeakIn[slot], residual);
                    firstPeakOut[slot] = std::max(firstPeakOut[slot], residual * gain);
                } else if ((hit == 0 || hit == 7) && t > 0.05 && t < 0.15) {
                    bodyPeakIn[slot] = std::max(bodyPeakIn[slot], residual);
                    bodyPeakOut[slot] = std::max(bodyPeakOut[slot], residual * gain);
                }
            }
        }
        const auto reduction = [](double in, double out) { return toDb(in / std::max(out, 1.0e-30)); };
        std::cout << "kick " << toDb(peak) << " dBFS: max GR " << -minDb << " dB (static " << -toDb(floorGain)
                  << "); residual GR first 10 ms / body: isolated " << reduction(firstPeakIn[0], firstPeakOut[0])
                  << " / " << reduction(bodyPeakIn[0], bodyPeakOut[0]) << " dB, 8th hit "
                  << reduction(firstPeakIn[1], firstPeakOut[1]) << " / " << reduction(bodyPeakIn[1], bodyPeakOut[1])
                  << " dB; worst step " << worstStep << " dB/sample, worst re-dip " << worstUndershoot << " dB\n";
        require(worstStep < 0.05, "gain moved too fast for a smooth opto attack");
        require(worstUndershoot < 0.05, "gain dipped again while recovering");
    }
}

void testResidualHarmonics() {
    const auto rate = 48000.0;
    std::cout << "residual 1.5x^2+0.5x^4, 100 Hz (dBc vs input fundamental): level: H2 dry->gained, H4 dry->gained\n";
    for (const auto level : { -24.0, -12.0, -6.0, 0.0, 6.0 }) {
        const auto peak = dbToPeak(level);
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        const auto settleCount = samples(rate, 8.0);
        for (std::size_t n = 0; n < settleCount; ++n)
            compressor.nextGain(sine(peak, 100.0, rate, n));
        std::vector<float> dry, gained;
        for (std::size_t n = 0; n < samples(rate, 1.0); ++n) {
            const auto x = sine(peak, 100.0, rate, settleCount + n);
            const auto residual = evenResidual(x);
            dry.push_back(residual);
            gained.push_back(residual * compressor.nextGain(x));
        }
        const auto dbc = [&](const std::vector<float>& signal, double harmonic) {
            return toDb(goertzel(signal, 100.0 * harmonic, rate) / static_cast<double>(peak));
        };
        const auto h2Change = dbc(gained, 2.0) - dbc(dry, 2.0);
        const auto h4Change = dbc(gained, 4.0) - dbc(dry, 4.0);
        std::cout << std::fixed << std::setprecision(2) << "  " << std::setw(6) << level << ": "
                  << dbc(dry, 2.0) << " -> " << dbc(gained, 2.0) << ", " << dbc(dry, 4.0) << " -> "
                  << dbc(gained, 4.0) << std::defaultfloat << '\n';
        require(std::abs(h2Change - h4Change) < 0.1, "gain changed the even harmonic balance");
    }
}

void measureCpu() {
    const auto rate = 96000.0;
    const auto input = program(rate, 10.0);
    double best = 1.0e9;
    float sink = 0.0f;
    for (int repeat = 0; repeat < 5; ++repeat) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(rate);
        const auto start = std::chrono::steady_clock::now();
        for (const auto x : input)
            sink += compressor.nextGain(x);
        const auto elapsed = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
        best = std::min(best, elapsed / static_cast<double>(input.size()));
    }
    require(std::isfinite(sink), "cpu sink not finite");
    std::cout << "cpu: " << best << " ns/sample (10 s at 96 kHz, best of 5)\n";
}
void testInvalidRatesAndStaticCurveExtremes() {
    for (const double badRate : { 0.0, -48000.0, std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity() }) {
        yinyeng::YangCompressor compressor;
        compressor.prepare(badRate);
        for (int i = 0; i < 4800; ++i)
            require(std::isfinite(compressor.nextGain(1.0f)), "bad sample rate produced non-finite gain");
        require(compressor.currentGain() < 0.9f, "bad sample rate froze YangCompressor");
    }
    const auto infGain = yinyeng::YangCompressor::staticGain(std::numeric_limits<float>::infinity());
    const auto nanGain = yinyeng::YangCompressor::staticGain(std::numeric_limits<float>::quiet_NaN());
    require(std::isfinite(infGain) && infGain > 0.6f && infGain < 0.7f, "staticGain(+Inf) did not saturate cleanly");
    require(std::isfinite(nanGain) && nanGain == 1.0f, "staticGain(NaN) was not unity");
}
}

int main() {
    testParity();
    testSilenceIsExact();
    testFiniteAndBounded();
    testRatesAgree();
    testBlockSizesAndReset();
    testRipple();
    testStaticCurve();
    testInvalidRatesAndStaticCurveExtremes();
    testAttackAndRelease();
    testKick();
    testResidualHarmonics();
    measureCpu();
    std::cout << "PASS: YANG compressor parity, silence, stability, block and rate invariance\n";
    return 0;
}
