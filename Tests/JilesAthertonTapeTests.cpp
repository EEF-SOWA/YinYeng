#include "DSP/JilesAthertonTape.h"
#include "support/Require.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

namespace {
using yinyeng::JilesAthertonTape;
using Solver = JilesAthertonTape::Solver;

double dB(double ratio) {
    return 20.0 * std::log10(std::max(ratio, 1.0e-30));
}

bool sameBits(float a, float b) {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::memcpy(&x, &a, sizeof x);
    std::memcpy(&y, &b, sizeof y);
    return x == y;
}

// Hann-windowed single-bin amplitude estimate over [from, end).
double toneAmplitude(const std::vector<float>& signal, std::size_t from, double hz, double sampleRate) {
    const auto count = signal.size() - from;
    double real = 0.0;
    double imag = 0.0;
    for (std::size_t index = from; index < signal.size(); ++index) {
        const auto n = static_cast<double>(index - from);
        const auto window = 0.5 - 0.5 * std::cos(2.0 * M_PI * n / static_cast<double>(count));
        const auto phase = 2.0 * M_PI * hz * static_cast<double>(index) / sampleRate;
        real += window * signal[index] * std::cos(phase);
        imag += window * signal[index] * std::sin(phase);
    }
    return 4.0 * std::sqrt(real * real + imag * imag) / static_cast<double>(count);
}

std::vector<float> sine(double hz, double amplitude, double sampleRate, std::size_t count) {
    std::vector<float> out(count);
    for (std::size_t index = 0; index < count; ++index)
        out[index] = static_cast<float>(amplitude * std::sin(2.0 * M_PI * hz * static_cast<double>(index) / sampleRate));
    return out;
}

// Deterministic music-like program: bass, a vibrato voice, upper partials, noise and a level swell.
std::vector<float> program(double sampleRate, std::size_t count, double peak) {
    std::vector<float> out(count);
    std::uint32_t seed = 0x2468ACE1u;
    for (std::size_t index = 0; index < count; ++index) {
        const auto t = static_cast<double>(index) / sampleRate;
        seed = seed * 1664525u + 1013904223u;
        const auto noise = static_cast<double>(seed >> 8) / 16777216.0 - 0.5;
        const auto swell = 0.55 + 0.45 * std::sin(2.0 * M_PI * 0.7 * t);
        const auto voice = std::sin(2.0 * M_PI * 220.0 * t + 2.0 * std::sin(2.0 * M_PI * 5.0 * t));
        const auto value = 0.45 * std::sin(2.0 * M_PI * 55.0 * t) + 0.3 * voice * swell
            + 0.12 * std::sin(2.0 * M_PI * 1320.0 * t) + 0.06 * std::sin(2.0 * M_PI * 4400.0 * t) * swell
            + 0.03 * std::sin(2.0 * M_PI * 9000.0 * t) + 0.04 * noise;
        out[index] = static_cast<float>(peak * value);
    }
    return out;
}

std::vector<float> render(const std::vector<float>& input, double sampleRate, float amount,
                          Solver solver = Solver::rk2) {
    JilesAthertonTape tape;
    tape.setSolver(solver);
    tape.prepare(sampleRate);
    auto out = input;
    tape.process(out.data(), out.size(), amount);
    return out;
}

// Fundamental gain in dB of a sine through a fresh stage, measured over the second half.
double toneGainDb(double hz, double levelDb, double sampleRate, float amount = 1.0f, Solver solver = Solver::rk2) {
    const auto amplitude = std::pow(10.0, levelDb / 20.0);
    const auto count = static_cast<std::size_t>(sampleRate / 4.0);
    const auto out = render(sine(hz, amplitude, sampleRate, count), sampleRate, amount, solver);
    return dB(toneAmplitude(out, count / 2, hz, sampleRate) / amplitude);
}

void testAmountZeroIsBitExact() {
    auto input = program(96000.0, 9600, 1.5);
    input[100] = std::numeric_limits<float>::quiet_NaN();
    input[200] = std::numeric_limits<float>::infinity();
    JilesAthertonTape tape;
    tape.prepare(96000.0);
    for (std::size_t index = 0; index < 4800; ++index)
        require(std::isfinite(tape.process(input[index] * 0.0f + 0.5f, 1.0f)), "warm-up was not finite");
    for (const auto value : input)
        require(sameBits(tape.process(value, 0.0f), value), "amount 0 did not return the input bit-exact");
    require(tape.getIrreversibleMagnetisation() == 0.0, "amount 0 kept magnetic state");
    require(sameBits(tape.process(-0.0f, 0.0f), -0.0f), "amount 0 changed a signed zero");
}

void testSilenceReturnsToExactZero() {
    constexpr double rate = 96000.0;
    {
        JilesAthertonTape tape;
        tape.prepare(rate);
        for (int index = 0; index < 96000; ++index)
            require(tape.process(0.0f, 1.0f) == 0.0f, "fresh stage did not keep digital silence silent");
    }
    const char* names[] = { "60 Hz +6 dBFS", "DC 1.0", "1 kHz +-100", "half-wave 60 Hz" };
    for (int kind = 0; kind < 4; ++kind) {
        JilesAthertonTape tape;
        tape.prepare(rate);
        for (int index = 0; index < 48000; ++index) {
            const auto t = static_cast<double>(index) / rate;
            const auto bass = 2.0 * std::sin(2.0 * M_PI * 60.0 * t);
            const auto value = kind == 0 ? bass
                : kind == 1 ? 1.0
                : kind == 2 ? 100.0 * std::sin(2.0 * M_PI * 1000.0 * t)
                            : std::max(bass, 0.0);
            tape.process(static_cast<float>(value), 1.0f);
        }
        double belowMs = -1.0;
        double zeroMs = -1.0;
        for (int index = 0; index < 96000; ++index) {
            const auto out = tape.process(0.0f, 1.0f);
            const auto ms = 1000.0 * index / rate;
            if (std::abs(out) >= 1.0e-5f)
                belowMs = -1.0;
            else if (belowMs < 0.0)
                belowMs = ms;
            if (out != 0.0f)
                zeroMs = -1.0;
            else if (zeroMs < 0.0)
                zeroMs = ms;
        }
        std::cout << "  silence after " << names[kind] << ": < -100 dBFS at " << belowMs << " ms, exact zero at "
                  << zeroMs << " ms\n";
        require(belowMs >= 0.0 && belowMs < 50.0, "stage did not fall under -100 dBFS within 50 ms");
        require(zeroMs >= 0.0 && zeroMs < 100.0, "stage did not return to exact zero");
    }
}

void testFiniteForHugeInputsAndLongDc() {
    for (const auto rate : { 44100.0, 96000.0, 384000.0 }) {
        for (const auto solver : { Solver::rk2, Solver::rk4 }) {
            JilesAthertonTape tape;
            tape.setSolver(solver);
            tape.prepare(rate);
            std::uint32_t seed = 1u;
            float peak = 0.0f;
            const auto check = [&](float value) {
                const auto out = tape.process(value, 1.0f);
                require(std::isfinite(out), "stage output was not finite");
                peak = std::max(peak, std::abs(out));
            };
            for (int index = 0; index < 20000; ++index) {
                seed = seed * 1664525u + 1013904223u;
                check(static_cast<float>(200.0 * (static_cast<double>(seed >> 8) / 16777216.0 - 0.5)));
            }
            for (int index = 0; index < 20000; ++index)
                check((index / 3) % 2 == 0 ? 100.0f : -100.0f);
            // 10 s of DC at full scale and at +40 dB, both polarities.
            const auto dcSamples = static_cast<int>(rate * 2.5);
            for (const auto level : { 1.0f, 100.0f, -100.0f, -1.0f })
                for (int index = 0; index < dcSamples; ++index)
                    check(level);
            // Full-band +-100 noise saturates every sample, and the playback inverses lift that
            // square-ish top band (2.2 at 96 kHz, 3.5 at 44.1 kHz). This only guards blow-up;
            // oversampled program never carries it (ceiling check below).
            std::cout << "  abuse peak at " << rate << (solver == Solver::rk2 ? " RK2: " : " RK4: ") << peak << '\n';
            require(peak < 5.0f, "stage output blew up");
        }
    }
    const auto hot = render(program(96000.0, 96000, 4.0), 96000.0, 1.0f);
    float programPeak = 0.0f;
    for (const auto value : hot)
        programPeak = std::max(programPeak, std::abs(value));
    std::cout << "  program +12 dBFS peak " << programPeak << '\n';
    require(programPeak < 0.95f, "hot program escaped the tape ceiling");
}

void testPrepareAtSupportedRates() {
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0, 384000.0 }) {
        const auto quiet = toneGainDb(1000.0, -30.0, rate);
        const auto hot = toneGainDb(1000.0, 0.0, rate);
        const auto bump = toneGainDb(60.0, -30.0, rate);
        const auto high = toneGainDb(10000.0, -30.0, rate);
        std::cout << "  rate " << rate << ": 1 kHz -30 dBFS " << quiet << " dB, 0 dBFS " << hot << " dB, 60 Hz "
                  << bump << " dB, 10 kHz " << high << " dB\n";
        require(std::abs(quiet) < 0.2, "quiet 1 kHz gain was not unity");
        require(std::abs(hot + 3.2) < 0.3, "0 dBFS compression depends on the sample rate");
        require(bump > 0.7 && bump < 1.7, "head bump missing or too strong");
        require(high > -0.6 && high < 0.2, "quiet 10 kHz was not kept");
    }
}

void testBlockSizesAreBitIdentical() {
    constexpr double rate = 96000.0;
    const auto input = program(rate, 48000, 1.6);
    for (const auto solver : { Solver::rk2, Solver::rk4 }) {
        const auto oneShot = render(input, rate, 0.8f, solver);
        for (const std::size_t block : { std::size_t { 1 }, std::size_t { 16 }, std::size_t { 4096 }, std::size_t { 0 } }) {
            JilesAthertonTape tape;
            tape.setSolver(solver);
            tape.prepare(rate);
            auto out = input;
            const std::size_t mixed[] = { 7, 4096, 1, 333, 16, 2048, 5 };
            std::size_t position = 0;
            for (std::size_t call = 0; position < out.size(); ++call) {
                const auto size = std::min(block == 0 ? mixed[call % 7] : block, out.size() - position);
                tape.process(out.data() + position, size, 0.8f);
                position += size;
            }
            for (std::size_t index = 0; index < out.size(); ++index)
                require(sameBits(out[index], oneShot[index]), "block size changed the output");
        }
    }
}

void testResetRestoresFreshState() {
    constexpr double rate = 192000.0;
    const auto first = program(rate, 40000, 2.0);
    const auto second = program(rate, 20000, 0.7);
    const auto fresh = render(second, rate, 1.0f);
    JilesAthertonTape tape;
    tape.prepare(rate);
    auto scratch = first;
    tape.process(scratch.data(), scratch.size(), 1.0f);
    require(tape.getIrreversibleMagnetisation() != 0.0, "test setup left no magnetisation");
    tape.reset();
    auto out = second;
    tape.process(out.data(), out.size(), 1.0f);
    for (std::size_t index = 0; index < out.size(); ++index)
        require(sameBits(out[index], fresh[index]), "reset() did not restore the fresh state");
}

// YIN-side parity: the stage must be exactly sign-equivariant from the zero state.
void testOddSymmetry() {
    constexpr double rate = 96000.0;
    auto input = program(rate, 96000, 2.0);
    // An asymmetric section so the state is driven off-centre on the way.
    for (std::size_t index = 30000; index < 40000; ++index)
        input[index] = std::max(input[index], 0.0f) * 2.0f;
    auto negated = input;
    for (auto& value : negated)
        value = -value;
    for (const auto solver : { Solver::rk2, Solver::rk4 }) {
        for (const auto amount : { 1.0f, 0.6f }) {
            const auto out = render(input, rate, amount, solver);
            const auto flipped = render(negated, rate, amount, solver);
            for (std::size_t index = 0; index < out.size(); ++index)
                require(sameBits(flipped[index], -out[index]), "stage is not exactly odd-symmetric");
        }
    }
    // Spectral form of the same rule on a hot tone.
    const auto count = static_cast<std::size_t>(rate / 2.0);
    const auto out = render(sine(1000.0, 1.0, rate, count), rate, 1.0f);
    const auto f1 = toneAmplitude(out, count / 2, 1000.0, rate);
    const auto h2 = dB(toneAmplitude(out, count / 2, 2000.0, rate) / f1);
    const auto h4 = dB(toneAmplitude(out, count / 2, 4000.0, rate) / f1);
    std::cout << "  parity: 1 kHz 0 dBFS h2 " << h2 << " dBc, h4 " << h4 << " dBc\n";
    require(h2 < -120.0 && h4 < -120.0, "stage produced even harmonics from the zero state");
}

// Remanence after an asymmetric burst is the only even source; the leak must drain it.
void testRemanenceLeaksAway() {
    constexpr double rate = 96000.0;
    JilesAthertonTape tape;
    tape.prepare(rate);
    // A quiet tone under the half-wave keeps the gaps out of the digital-silence demagnetiser.
    for (int index = 0; index < 9600; ++index) {
        const auto t = index / rate;
        const auto bass = 2.0 * std::sin(2.0 * M_PI * 50.0 * t);
        tape.process(static_cast<float>(std::max(bass, 0.0) + 0.01 * std::sin(2.0 * M_PI * 1000.0 * t)), 1.0f);
    }
    const auto remanence = tape.getIrreversibleMagnetisation();
    const auto window = static_cast<std::size_t>(rate * 0.1);
    std::vector<double> h2;
    std::vector<double> dc;
    for (int second = 0; second < 2; ++second) {
        const auto count = static_cast<std::size_t>(rate);
        std::vector<float> out(count);
        for (std::size_t index = 0; index < count; ++index) {
            const auto t = static_cast<double>(index) / rate;
            out[index] = tape.process(static_cast<float>(0.1 * std::sin(2.0 * M_PI * 1000.0 * t)), 1.0f);
        }
        for (const auto start : { std::size_t { 0 }, count - window }) {
            std::vector<float> part(out.begin() + static_cast<std::ptrdiff_t>(start),
                                    out.begin() + static_cast<std::ptrdiff_t>(start + window));
            double sum = 0.0;
            for (const auto value : part)
                sum += value;
            const auto f1 = toneAmplitude(part, 0, 1000.0, rate);
            h2.push_back(dB(toneAmplitude(part, 0, 2000.0, rate) / f1));
            dc.push_back(dB(std::abs(sum) / static_cast<double>(window) / f1));
        }
    }
    std::cout << "  remanence after half-wave burst M=" << remanence << "; -20 dBFS tone h2 / DC re f1: 0-0.1 s "
              << h2[0] << " / " << dc[0] << " dB, 0.9-1 s " << h2[1] << " / " << dc[1] << " dB, 1.9-2 s " << h2[3]
              << " / " << dc[3] << " dB\n";
    require(std::abs(remanence) > 1.0e-3, "test setup left no remanence");
    require(h2[3] < h2[0] - 30.0 && h2[3] < -90.0, "remanence kept adding even harmonics");
    require(dc[3] < dc[0] - 30.0, "remanence DC did not leak away");
}

void testCompressionCurve() {
    constexpr double rate = 96000.0;
    std::cout << "  1 kHz in -> out (dBFS peak) / h3 h5 h7 dBc:\n";
    double previousOut = -1.0e9;
    double previousGain = 1.0e9;
    for (int level = -30; level <= 12; level += 3) {
        const auto amplitude = std::pow(10.0, level / 20.0);
        const auto count = static_cast<std::size_t>(rate / 4.0);
        const auto out = render(sine(1000.0, amplitude, rate, count), rate, 1.0f);
        const auto f1 = toneAmplitude(out, count / 2, 1000.0, rate);
        const auto outDb = dB(f1);
        std::cout << "    " << level << " -> " << outDb << "  (" << outDb - level << " dB)  "
                  << dB(toneAmplitude(out, count / 2, 3000.0, rate) / f1) << " "
                  << dB(toneAmplitude(out, count / 2, 5000.0, rate) / f1) << " "
                  << dB(toneAmplitude(out, count / 2, 7000.0, rate) / f1) << '\n';
        require(outDb > previousOut, "output level fell as input rose");
        if (level >= -9)
            require(outDb - level < previousGain + 1.0e-3, "gain reduction was not monotonic above -9 dBFS");
        if (level <= -18)
            require(std::abs(outDb - level) < 0.25, "quiet levels were not left at unity");
        previousOut = outDb;
        previousGain = outDb - level;
    }
    require(previousGain < -10.0, "+12 dBFS was not compressed by 10 dB");
}

void testHighsLoseMoreWhenHot() {
    constexpr double rate = 96000.0;
    std::cout << "  gain dB by level (-30 / -12 / 0 / +6 dBFS):\n";
    double lossAt[4][2] = {};
    for (const auto hz : { 1000.0, 5000.0, 10000.0, 15000.0 }) {
        std::cout << "    " << hz << " Hz:";
        int row = 0;
        for (const auto level : { -30.0, -12.0, 0.0, 6.0 }) {
            const auto gain = toneGainDb(hz, level, rate);
            std::cout << ' ' << gain;
            if (hz == 1000.0)
                lossAt[row][0] = gain;
            if (hz == 10000.0)
                lossAt[row][1] = gain;
            ++row;
        }
        std::cout << '\n';
    }
    require(std::abs(lossAt[0][1] - lossAt[0][0]) < 0.5, "quiet highs were dulled");
    // The record-path loss that keeps Eco's aliasing down caps the 0 dBFS margin near 1.8 dB.
    require(lossAt[2][1] < lossAt[2][0] - 1.5 && lossAt[3][1] < lossAt[3][0] - 2.0,
            "hot highs did not lose more than mids");
    std::cout << "  quiet -30 dBFS gain at amount 0.25 / 0.5 / 0.75 / 1:\n";
    for (const auto hz : { 1000.0, 10000.0, 15000.0, 20000.0 }) {
        std::cout << "    " << hz << " Hz:";
        for (const auto amount : { 0.25f, 0.5f, 0.75f, 1.0f }) {
            const auto gain = toneGainDb(hz, -30.0, rate, amount);
            std::cout << ' ' << gain;
            if (hz <= 10000.0)
                require(std::abs(gain) < 0.5, "partial tape amount dipped a quiet tone");
        }
        std::cout << '\n';
    }
}

void testSolversOnHotHighs() {
    std::cout << "  hot highs, f1 gain dB / in-band alias dBc / peak (RK2 | RK4 | RK4 at 768 kHz):\n";
    for (const auto rate : { 96000.0, 192000.0, 384000.0 }) {
        for (const auto hz : { 10000.0, 15000.0, 20000.0 }) {
            for (const auto level : { 0.0, 6.0, 12.0 }) {
                std::cout << "    " << rate / 1000.0 << "k " << hz << " Hz " << level << " dBFS:";
                const auto amplitude = std::pow(10.0, level / 20.0);
                for (int variant = 0; variant < 3; ++variant) {
                    const auto solver = variant == 0 ? Solver::rk2 : Solver::rk4;
                    const auto runRate = variant == 2 ? 768000.0 : rate;
                    const auto count = static_cast<std::size_t>(runRate / 5.0);
                    const auto out = render(sine(hz, amplitude, runRate, count), runRate, 1.0f, solver);
                    float peak = 0.0f;
                    for (const auto value : out) {
                        require(std::isfinite(value), "solver went non-finite on a hot high");
                        peak = std::max(peak, std::abs(value));
                    }
                    // The playback inverses lift the ultrasonic products of +12 dBFS top-octave tones
                    // to ~1.3 at 96 kHz; the caller's ceilings follow the stage.
                    require(peak < 1.4f, "solver overshot on a hot high");
                    const auto f1 = toneAmplitude(out, count / 2, hz, runRate);
                    double alias = 0.0;
                    for (int order = 3; order <= 61; order += 2) {
                        auto folded = std::fmod(order * hz, runRate);
                        folded = folded > runRate / 2.0 ? runRate - folded : folded;
                        if (order * hz > runRate / 2.0 && folded > 20.0 && folded < 20000.0 && std::abs(folded - hz) > 1.0) {
                            const auto bin = toneAmplitude(out, count / 2, folded, runRate);
                            alias += bin * bin;
                        }
                    }
                    const auto aliasDb = 10.0 * std::log10(alias / (f1 * f1) + 1.0e-30);
                    std::cout << "  " << dB(f1 / amplitude) << " / " << aliasDb << " / " << peak << (variant < 2 ? " |" : "");
                    // Eco's internal rate: the old ADAA tanh stage folded this tone to -66 dBc.
                    if (variant == 0 && rate == 96000.0 && hz == 15000.0 && level == 0.0)
                        require(aliasDb < -50.0, "15 kHz at 0 dBFS aliased above -50 dBc at 96 kHz");
                    if (variant == 0 && rate == 96000.0 && hz == 10000.0 && level == 0.0)
                        require(aliasDb < -55.0, "10 kHz at 0 dBFS aliased above -55 dBc at 96 kHz");
                }
                std::cout << '\n';
            }
        }
    }
    // RK2 tracks RK4 within 0.1 dB where the field steps stay under the substep span.
    for (const auto rate : { 96000.0, 192000.0, 384000.0 })
        for (const auto level : { -12.0, 0.0, 6.0 })
            require(std::abs(toneGainDb(1000.0, level, rate, 1.0f, Solver::rk2)
                             - toneGainDb(1000.0, level, rate, 1.0f, Solver::rk4)) < 0.1,
                    "RK2 and RK4 disagree on a 1 kHz tone");
}

void testCopyStateFromCarriesMagnetisation() {
    JilesAthertonTape source;
    source.prepare(96000.0);
    auto input = program(96000.0, 9600, 2.0);
    source.process(input.data(), input.size(), 1.0f);
    JilesAthertonTape target;
    target.prepare(192000.0);
    target.copyStateFrom(source);
    require(target.getIrreversibleMagnetisation() == source.getIrreversibleMagnetisation() && target.getIrreversibleMagnetisation() != 0.0,
            "copyStateFrom() did not carry the magnetisation");
    require(std::isfinite(target.process(0.3f, 1.0f)), "takeover output was not finite");
}

void benchmark() {
    constexpr double rate = 96000.0;
    const auto count = static_cast<std::size_t>(rate * 10.0);
    const struct {
        const char* name;
        std::vector<float> input;
    } cases[] = {
        { "program -12 dBFS", program(rate, count, 0.25) },
        { "program 0 dBFS", program(rate, count, 1.0) },
        { "program +6 dBFS", program(rate, count, 2.0) },
        { "15 kHz +6 dBFS", sine(15000.0, 2.0, rate, count) },
        { "10 kHz +18 dBFS (past the Langevin table)", sine(10000.0, 8.0, rate, count) },
        { "15 kHz +40 dBFS", sine(15000.0, 100.0, rate, count) },
    };
    std::cout << "  CPU at 96 kHz over 10 s, ns/sample (RK2 / RK4):\n";
    for (const auto& item : cases) {
        std::cout << "    " << item.name << ':';
        for (const auto solver : { Solver::rk2, Solver::rk4 }) {
            JilesAthertonTape tape;
            tape.setSolver(solver);
            tape.prepare(rate);
            auto out = item.input;
            const auto start = std::chrono::steady_clock::now();
            tape.process(out.data(), out.size(), 1.0f);
            const auto stop = std::chrono::steady_clock::now();
            double sum = 0.0;
            float peak = 0.0f;
            for (const auto value : out) {
                sum += value;
                peak = std::max(peak, std::abs(value));
            }
            require(std::isfinite(sum), "benchmark output was not finite");
            std::cout << ' ' << std::chrono::duration<double, std::nano>(stop - start).count() / static_cast<double>(count)
                      << " (peak " << peak << ')';
        }
        std::cout << '\n';
    }
}
void testBadSampleRatesAndAmountsStayFinite() {
    for (const double badRate : { 0.0, -48000.0, std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity() }) {
        JilesAthertonTape tape;
        tape.prepare(badRate);
        for (int i = 0; i < 512; ++i) {
            const auto out = tape.process(i < 256 ? 0.5f : 0.0f, 1.0f);
            require(std::isfinite(out), "tape produced non-finite output after invalid prepare rate");
        }
    }
    JilesAthertonTape tape;
    tape.prepare(48000.0);
    require(std::isfinite(tape.process(0.5f, 1.0f)), "warm-up failed");
    require(sameBits(tape.process(0.25f, std::numeric_limits<float>::infinity()), 0.25f),
            "infinite amount did not bypass bit-exact");
    require(tape.getIrreversibleMagnetisation() == 0.0, "infinite amount kept magnetic state");
    require(std::isfinite(tape.process(0.5f, 4.0f)), "over-unity amount was not finite");
}
} // namespace

int main() {
    testAmountZeroIsBitExact();
    testSilenceReturnsToExactZero();
    testFiniteForHugeInputsAndLongDc();
    testPrepareAtSupportedRates();
    testBadSampleRatesAndAmountsStayFinite();
    testBlockSizesAreBitIdentical();
    testResetRestoresFreshState();
    testOddSymmetry();
    testRemanenceLeaksAway();
    testCompressionCurve();
    testHighsLoseMoreWhenHot();
    testSolversOnHotHighs();
    testCopyStateFromCarriesMagnetisation();
    benchmark();
    std::cout << "JilesAthertonTape tests passed\n";
    return 0;
}
