// Bit parity of the Rust port (rust/yinyeng-dsp-ffi) against the C++ DSP classes, in one
// process on the same inputs: every output and every state field must match bit for bit.
// CMake compiles this test's copy of the C++ sources with -ffp-contract=off, because Rust
// never fuses multiply-adds; the shipped YinYengDSP keeps clang's default (measured
// 2026-12-09: realistic input stays under -132 dBFS of the unfused result, and the tape's
// sample-alternating half-wave diverges to -34 dBFS, as arm64 and x86_64 C++ builds would).
#include "DSP/JilesAthertonTape.h"
#include "DSP/LevelMatcher.h"
#include "DSP/OddOrderShaper.h"
#include "DSP/YangCompressor.h"

#include <yinyeng_dsp_ffi.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool sameBits(float a, float b) noexcept {
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

bool sameBits(double a, double b) noexcept {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// The C++ classes have the header structs' field order and types (sizes checked in main),
// so bit_cast exposes their private state for a field-by-field compare.
void requireStateMatches(const yinyeng::LevelMatcher& ref, const YyLevelMatcher& rs) {
    const auto st = std::bit_cast<YyLevelMatcher>(ref);
    require(sameBits(st.dryEnergy, rs.dryEnergy) && sameBits(st.wetEnergy, rs.wetEnergy) && sameBits(st.gain, rs.gain)
                && sameBits(st.heldTarget, rs.heldTarget) && st.targetHold == rs.targetHold
                && st.targetHoldSamples == rs.targetHoldSamples
                && sameBits(st.analysisCoefficient, rs.analysisCoefficient)
                && sameBits(st.gainCoefficient, rs.gainCoefficient)
                && sameBits(st.sampleRate, rs.sampleRate),
            "LevelMatcher state differs from C++");
}

// Program-like powers with silence gaps, level jumps and hostile values mixed in.
void makePowers(std::vector<double>& dry, std::vector<double>& wet, std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    dry.resize(n);
    wet.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto segment = (i / 9000) % 4; // loud, quiet, silent, very loud
        const float level = segment == 0 ? 0.5f : segment == 1 ? 0.01f : segment == 2 ? 0.0f : 3.0f;
        const float d = level * noise(rng);
        const float w = level * (1.6f * noise(rng) + 0.2f);
        dry[i] = static_cast<double>(d) * static_cast<double>(d);
        wet[i] = static_cast<double>(w) * static_cast<double>(w);
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const double hostile[] = { nan, inf, -1.0, 1.0e40, 0.0 };
    for (std::size_t k = 0; k < std::size(hostile); ++k) {
        const auto at = (k + 1) * n / 7;
        dry[at] = hostile[k];
        wet[at + 1] = hostile[k];
    }
}

void testLevelMatcherParity() {
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0, 384000.0, 0.0, -5.0 }) {
        yinyeng::LevelMatcher ref;
        ref.prepare(rate);
        YyLevelMatcher rs;
        yy_level_matcher_init(&rs);
        yy_level_matcher_prepare(&rs, rate);

        std::vector<double> dry, wet;
        makePowers(dry, wet, 120000, static_cast<unsigned>(rate) + 7u);
        std::vector<float> gains(dry.size());

        // Uneven blocks, including 0 and 1; Auto Gain toggles per block.
        std::size_t pos = 0;
        bool enabled = true;
        for (std::size_t round = 0; pos < dry.size(); ++round) {
            const std::size_t sizes[] = { 0, 1, 16, 333, 4096 };
            const auto n = std::min(sizes[round % std::size(sizes)], dry.size() - pos);
            enabled = (round % 7) != 3;
            yy_level_matcher_process_block(&rs, dry.data() + pos, wet.data() + pos, gains.data() + pos, n, enabled);
            for (std::size_t i = pos; i < pos + n; ++i) {
                ref.observeEnergy(dry[i], wet[i]);
                require(sameBits(gains[i], ref.processGain(enabled)), "LevelMatcher gain differs from C++");
            }
            pos += n;
            requireStateMatches(ref, rs);
        }
        require(sameBits(static_cast<float>(rs.gain), ref.currentGain()), "LevelMatcher final gain differs");
        require(sameBits(yy_level_matcher_compensation_db(&rs), ref.compensationDb()),
                "LevelMatcher compensation dB differs");

        // copyState keeps the destination's coefficients, then both keep tracking.
        yinyeng::LevelMatcher refCopy;
        refCopy.prepare(96000.0);
        refCopy.copyStateFrom(ref);
        YyLevelMatcher rsCopy;
        yy_level_matcher_init(&rsCopy);
        yy_level_matcher_prepare(&rsCopy, 96000.0);
        yy_level_matcher_copy_state(&rsCopy, &rs);
        for (std::size_t i = 0; i < 20000; ++i) {
            float g = 0.0f;
            yy_level_matcher_process_block(&rsCopy, &dry[i], &wet[i], &g, 1, true);
            refCopy.observeEnergy(dry[i], wet[i]);
            require(sameBits(g, refCopy.processGain(true)), "LevelMatcher gain differs after copyState");
        }
        requireStateMatches(refCopy, rsCopy);

        ref.reset();
        yy_level_matcher_reset(&rs);
        require(sameBits(yy_level_matcher_compensation_db(&rs), ref.compensationDb()), "LevelMatcher reset differs");
    }
}

// Drive-domain input: quiet and hot passages, DC, denormal range, a NaN-free hostile tail.
std::vector<float> makeShaperInput(std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto segment = (i / 7000) % 9;
        const float t = static_cast<float>(i);
        // Slow loud input keeps |x| large while the ADAA step sits just above its 1e-6 floor,
        // where a rounding difference in the antiderivative is amplified most.
        const float slow = std::sin(2.0f * 3.14159265f * 20.0f * t / 384000.0f);
        const float dcLevel = 0.5f + 39.5f * static_cast<float>((i / 7000) % 5) / 4.0f;
        x[i] = segment == 0   ? 0.8f * std::sin(0.031f * t) + 0.2f * noise(rng)
               : segment == 1 ? 1.0e-3f * noise(rng)
               : segment == 2 ? 0.0f
               : segment == 3 ? 40.0f * noise(rng)
               : segment == 4 ? 0.5f + 1.0e-7f * noise(rng) // tiny steps hit the midpoint branch
               : segment == 5 ? 1.0e-35f * noise(rng)
               : segment == 6 ? 4.0f * slow
               : segment == 7 ? 40.0f * slow
                              : dcLevel + 1.0e-5f * noise(rng);
    }
    x[n / 3] = 3.0e38f;
    x[n / 3 + 1] = -3.0e38f;
    return x;
}

void testOddOrderShaperParity() {
    const auto x = makeShaperInput(400000, 11u);
    std::vector<float> env(x.size());
    float follower = 0.0f;
    for (std::size_t i = 0; i < x.size(); ++i) {
        follower = std::max(std::abs(x[i]), follower * 0.999f);
        env[i] = (i / 20000) % 5 == 4 ? -follower : follower; // sign-blind law sees negatives too
    }

    yinyeng::OddOrderShaper ref;
    ref.prepare(96000.0);
    YyOddOrderShaper rs;
    yy_odd_order_shaper_init(&rs);
    yy_odd_order_shaper_prepare(&rs, 96000.0);

    std::vector<float> out(x);
    std::size_t pos = 0;
    for (std::size_t round = 0; pos < x.size(); ++round) {
        const std::size_t sizes[] = { 0, 1, 16, 333, 4096 };
        const auto n = std::min(sizes[round % std::size(sizes)], x.size() - pos);
        const bool antialias = (round % 9) != 4;
        // In place on the Rust side.
        yy_odd_order_shaper_process_block(&rs, out.data() + pos, env.data() + pos, out.data() + pos, n, antialias);
        for (std::size_t i = pos; i < pos + n; ++i)
            require(sameBits(out[i], ref.process(x[i], env[i], antialias)), "OddOrderShaper output differs from C++");
        pos += n;
        require(sameBits(std::bit_cast<YyOddOrderShaper>(ref).lastInput, rs.lastInput),
                "OddOrderShaper history differs from C++");
    }

    yinyeng::OddOrderShaper refCopy;
    refCopy.copyStateFrom(ref);
    YyOddOrderShaper rsCopy;
    yy_odd_order_shaper_init(&rsCopy);
    yy_odd_order_shaper_copy_state(&rsCopy, &rs);
    float y = 0.0f;
    yy_odd_order_shaper_process_block(&rsCopy, &x[5], &env[5], &y, 1, true);
    require(sameBits(y, refCopy.process(x[5], env[5])), "OddOrderShaper differs after copyState");

    ref.reset();
    yy_odd_order_shaper_reset(&rs);
    require(rs.lastInput == 0.0, "OddOrderShaper reset left history");
}

void requireStateMatches(const yinyeng::JilesAthertonTape& ref, const YyJilesAthertonTape& rs) {
    const auto st = std::bit_cast<YyJilesAthertonTape>(ref);
    const YyTapeBiquad* a[] = { &st.preEmphasis, &st.deEmphasis, &st.recordLoss, &st.recordInverse,
                                &st.headBump, &st.gapLoss, &st.droopCompensation };
    const YyTapeBiquad* b[] = { &rs.preEmphasis, &rs.deEmphasis, &rs.recordLoss, &rs.recordInverse,
                                &rs.headBump, &rs.gapLoss, &rs.droopCompensation };
    for (int k = 0; k < 7; ++k)
        require(sameBits(a[k]->b0, b[k]->b0) && sameBits(a[k]->b1, b[k]->b1) && sameBits(a[k]->b2, b[k]->b2)
                    && sameBits(a[k]->a1, b[k]->a1) && sameBits(a[k]->a2, b[k]->a2) && sameBits(a[k]->s1, b[k]->s1)
                    && sameBits(a[k]->s2, b[k]->s2),
                "JilesAthertonTape filter differs from C++");
    require(st.solver == rs.solver && sameBits(st.irreversible, rs.irreversible)
                && sameBits(st.previousField, rs.previousField) && sameBits(st.previousValue, rs.previousValue)
                && sameBits(st.previousAntiderivative, rs.previousAntiderivative)
                && sameBits(st.leakCoefficient, rs.leakCoefficient) && sameBits(st.demagCoefficient, rs.demagCoefficient)
                && st.silenceHoldSamples == rs.silenceHoldSamples && st.quietSamples == rs.quietSamples
                && st.fresh == rs.fresh,
            "JilesAthertonTape state differs from C++");
}

// Programme mix, hot highs (substeps), silence (the reset path), huge values and NaN.
std::vector<float> makeTapeInput(std::size_t n, double rate, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto t = static_cast<double>(i) / rate;
        const auto segment = (i / 6000) % 6;
        const auto tone = [t](double hz) { return static_cast<float>(std::sin(2.0 * M_PI * hz * t)); };
        x[i] = segment == 0   ? 1.5f * tone(97.0) + 0.4f * tone(7311.0) + 0.05f * noise(rng)
               : segment == 1 ? tone(15000.0) // 0 dBFS top octave forces RK substeps at low rates
               : segment == 2 ? 0.0f
               : segment == 3 ? 4.0f * tone(40.0) + 0.5f * noise(rng)
               : segment == 4 ? 1.0e-3f * tone(1000.0)
                              // Asymmetric and sign-alternating: the input most sensitive to rounding.
                              : (i % 2 ? 2.0f : -2.0f) * std::max(tone(53.0), 0.0f);
    }
    x[n / 5] = std::numeric_limits<float>::quiet_NaN();
    x[n / 5 + 1] = 3.0e38f;
    x[n / 5 + 2] = -std::numeric_limits<float>::infinity();
    return x;
}

void testJilesAthertonTapeParity() {
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        for (const bool rk4 : { false, true }) {
            yinyeng::JilesAthertonTape ref;
            ref.prepare(rate);
            ref.setSolver(rk4 ? yinyeng::JilesAthertonTape::Solver::rk4 : yinyeng::JilesAthertonTape::Solver::rk2);
            YyJilesAthertonTape rs;
            yy_tape_init(&rs);
            yy_tape_prepare(&rs, rate);
            yy_tape_set_solver(&rs, rk4);

            const auto x = makeTapeInput(72000, rate, static_cast<unsigned>(rate) + (rk4 ? 1u : 0u));
            std::vector<float> out(x), refOut(x);
            std::size_t pos = 0;
            for (std::size_t round = 0; pos < x.size(); ++round) {
                const std::size_t sizes[] = { 0, 1, 16, 333, 4096 };
                const auto n = std::min(sizes[round % std::size(sizes)], x.size() - pos);
                // Mostly full tape, some partial, and an occasional idle block that drops the state.
                const float amount = round % 11 == 5 ? 0.0f : round % 3 == 1 ? 0.6f : 1.0f;
                // Both sides use the block call: an idle block drops the state even when it is empty.
                yy_tape_process_block(&rs, out.data() + pos, n, amount);
                ref.process(refOut.data() + pos, n, amount);
                for (std::size_t i = pos; i < pos + n; ++i)
                    require(sameBits(out[i], refOut[i]), "JilesAthertonTape output differs from C++");
                pos += n;
                requireStateMatches(ref, rs);
            }

            yinyeng::JilesAthertonTape refCopy;
            refCopy.prepare(48000.0);
            refCopy.copyStateFrom(ref);
            YyJilesAthertonTape rsCopy;
            yy_tape_init(&rsCopy);
            yy_tape_prepare(&rsCopy, 48000.0);
            yy_tape_copy_state(&rsCopy, &rs);
            requireStateMatches(refCopy, rsCopy);
            float y = 0.4f, refY = 0.4f;
            yy_tape_process_block(&rsCopy, &y, 1, 1.0f);
            refCopy.process(&refY, 1, 1.0f);
            require(sameBits(y, refY), "JilesAthertonTape differs after copyState");

            ref.reset();
            yy_tape_reset(&rs);
            requireStateMatches(ref, rs);
        }
    }
}

void requireStateMatches(const yinyeng::YangCompressor& ref, const YyYangCompressor& rs) {
    const auto st = std::bit_cast<YyYangCompressor>(ref);
    require(sameBits(st.detectorCoefficient, rs.detectorCoefficient) && sameBits(st.attackCoefficient, rs.attackCoefficient)
                && sameBits(st.fastReleaseCoefficient, rs.fastReleaseCoefficient)
                && sameBits(st.slowChargeCoefficient, rs.slowChargeCoefficient)
                && sameBits(st.slowReleaseCoefficient, rs.slowReleaseCoefficient) && sameBits(st.meanSquare, rs.meanSquare)
                && sameBits(st.fastReduction, rs.fastReduction) && sameBits(st.slowReduction, rs.slowReduction),
            "YangCompressor state differs from C++");
}

// Detector input: bursts and holds (both release stages), silence (the floors), the
// ceiling, NaN and infinities.
std::vector<float> makeDetectorInput(std::size_t n, double rate, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto t = static_cast<double>(i) / rate;
        const auto segment = static_cast<std::size_t>(t / 0.25) % 6;
        const auto tone = static_cast<float>(std::sin(2.0 * M_PI * 100.0 * t));
        x[i] = segment == 0   ? 2.0f * tone // held compression charges the slow cell
               : segment == 1 ? 0.0f
               : segment == 2 ? ((i / 2400) % 4 == 0 ? 1.5f * noise(rng) : 0.05f * noise(rng)) // short bursts
               : segment == 3 ? 0.3f * tone
               : segment == 4 ? 60.0f * noise(rng) // above the detector ceiling
                              : 1.0e-9f * tone;
    }
    x[n / 3] = std::numeric_limits<float>::quiet_NaN();
    x[n / 3 + 1] = std::numeric_limits<float>::infinity();
    x[n / 3 + 2] = -3.0e38f;
    return x;
}

void testYangCompressorParity() {
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0, 384000.0, 0.0, -1.0 }) {
        yinyeng::YangCompressor ref;
        ref.prepare(rate);
        YyYangCompressor rs;
        yy_yang_compressor_init(&rs);
        yy_yang_compressor_prepare(&rs, rate);
        requireStateMatches(ref, rs);

        const auto x = makeDetectorInput(static_cast<std::size_t>(std::max(rate, 48000.0) * 3.0), std::max(rate, 48000.0),
                                         static_cast<unsigned>(std::abs(rate)) + 3u);
        std::vector<float> gains(x);
        std::size_t pos = 0;
        for (std::size_t round = 0; pos < x.size(); ++round) {
            const std::size_t sizes[] = { 0, 1, 16, 333, 4096 };
            const auto n = std::min(sizes[round % std::size(sizes)], x.size() - pos);
            // In place on the Rust side.
            yy_yang_compressor_process_block(&rs, gains.data() + pos, gains.data() + pos, n);
            for (std::size_t i = pos; i < pos + n; ++i)
                require(sameBits(gains[i], ref.nextGain(x[i])), "YangCompressor gain differs from C++");
            pos += n;
            requireStateMatches(ref, rs);
        }
        require(sameBits(yy_yang_compressor_current_gain(&rs), ref.currentGain()), "YangCompressor current gain differs");

        yinyeng::YangCompressor refCopy;
        refCopy.prepare(96000.0);
        refCopy.copyStateFrom(ref);
        YyYangCompressor rsCopy;
        yy_yang_compressor_init(&rsCopy);
        yy_yang_compressor_prepare(&rsCopy, 96000.0);
        yy_yang_compressor_copy_state(&rsCopy, &rs);
        requireStateMatches(refCopy, rsCopy);

        ref.reset();
        yy_yang_compressor_reset(&rs);
        requireStateMatches(ref, rs);
    }
    for (const float peak : { 0.0f, 1.0e-6f, 0.1f, 0.5f, 1.0f, 2.0f, 100.0f, 3.0e38f, -1.0f,
                              std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
        require(sameBits(yy_yang_compressor_static_gain(peak), yinyeng::YangCompressor::staticGain(peak)),
                "YangCompressor static curve differs from C++");
}

void testNullPointersAreNoOps() {
    YyLevelMatcher rs;
    yy_level_matcher_init(&rs);
    yy_level_matcher_prepare(&rs, 48000.0);
    const double p = 1.0;
    float g = -1.0f;
    yy_level_matcher_init(nullptr);
    yy_level_matcher_prepare(nullptr, 48000.0);
    yy_level_matcher_reset(nullptr);
    yy_level_matcher_copy_state(&rs, nullptr);
    yy_level_matcher_process_block(nullptr, &p, &p, &g, 1, true);
    yy_level_matcher_process_block(&rs, &p, nullptr, &g, 1, true);
    yy_level_matcher_process_block(&rs, &p, &p, nullptr, 1, true);
    require(g == -1.0f, "null pointer call wrote output");
    require(yy_level_matcher_compensation_db(nullptr) == 0.0f, "null state is not 0 dB");

    YyOddOrderShaper shaper { 0.5 };
    const float in = 1.0f;
    float out = -1.0f;
    yy_odd_order_shaper_init(nullptr);
    yy_odd_order_shaper_prepare(nullptr, 48000.0);
    yy_odd_order_shaper_reset(nullptr);
    yy_odd_order_shaper_copy_state(&shaper, nullptr);
    yy_odd_order_shaper_process_block(nullptr, &in, &in, &out, 1, true);
    yy_odd_order_shaper_process_block(&shaper, &in, nullptr, &out, 1, true);
    require(out == -1.0f && shaper.lastInput == 0.5, "null shaper call changed state or output");

    YyJilesAthertonTape tape;
    yy_tape_init(&tape);
    tape.irreversible = 0.25;
    float sample = 0.5f;
    yy_tape_init(nullptr);
    yy_tape_prepare(nullptr, 48000.0);
    yy_tape_reset(nullptr);
    yy_tape_set_solver(nullptr, true);
    yy_tape_copy_state(&tape, nullptr);
    yy_tape_process_block(nullptr, &sample, 1, 1.0f);
    yy_tape_process_block(&tape, nullptr, 1, 1.0f);
    require(sample == 0.5f && tape.irreversible == 0.25, "null tape call changed state or output");

    YyYangCompressor yang;
    yy_yang_compressor_init(&yang);
    yang.meanSquare = 0.25;
    float detector = 1.0f, gain = -1.0f;
    yy_yang_compressor_init(nullptr);
    yy_yang_compressor_prepare(nullptr, 48000.0);
    yy_yang_compressor_reset(nullptr);
    yy_yang_compressor_copy_state(&yang, nullptr);
    yy_yang_compressor_process_block(nullptr, &detector, &gain, 1);
    yy_yang_compressor_process_block(&yang, nullptr, &gain, 1);
    yy_yang_compressor_process_block(&yang, &detector, nullptr, 1);
    require(gain == -1.0f && yang.meanSquare == 0.25, "null compressor call changed state or output");
    require(yy_yang_compressor_current_gain(nullptr) == 1.0f, "null compressor gain is not unity");
}
} // namespace

int main() {
    static_assert(sizeof(YyLevelMatcher) == 56, "YyLevelMatcher layout differs from the Rust struct");
    static_assert(sizeof(yinyeng::LevelMatcher) == sizeof(YyLevelMatcher), "C++ LevelMatcher layout changed");
    static_assert(sizeof(yinyeng::OddOrderShaper) == sizeof(YyOddOrderShaper), "C++ OddOrderShaper layout changed");
    static_assert(sizeof(yinyeng::JilesAthertonTape) == sizeof(YyJilesAthertonTape), "C++ JilesAthertonTape layout changed");
    static_assert(sizeof(yinyeng::YangCompressor) == sizeof(YyYangCompressor), "C++ YangCompressor layout changed");
    testLevelMatcherParity();
    testOddOrderShaperParity();
    testJilesAthertonTapeParity();
    testYangCompressorParity();
    testNullPointersAreNoOps();
    std::cout << "PASS: Rust port matches C++ bit for bit\n";
    return 0;
}
