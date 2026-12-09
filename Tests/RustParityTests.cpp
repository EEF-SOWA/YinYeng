// Parity of the Rust port (rust/yinyeng-dsp-ffi) against the C++ DSP classes, in one
// process on the same inputs: every f32 output and every coefficient must match bit for
// bit; recursive f64 state within kStateRelTolerance (see there).
#include "DSP/LevelMatcher.h"

#include <yinyeng_dsp_ffi.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <utility>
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

// Policy (decided 2026-12-09): C++ keeps clang's default fused multiply-adds (fmla/fmadd on
// arm64, so shipped output and evidence stay put); Rust never fuses. f64 state may differ by
// ~1e-14 relative, so it is checked within this tolerance while f32 outputs stay bit exact.
constexpr double kStateRelTolerance = 1.0e-12;

void requireStateMatches(const yinyeng::LevelMatcher& ref, const YyLevelMatcher& rs) {
    // Same field order and types as the header struct (sizes checked in main).
    const auto st = std::bit_cast<YyLevelMatcher>(ref);
    for (const auto [a, b] : { std::pair { st.dryEnergy, rs.dryEnergy }, std::pair { st.wetEnergy, rs.wetEnergy },
                               std::pair { st.gain, rs.gain } })
        require(std::abs(a - b) <= kStateRelTolerance * std::max(std::abs(a), 1.0e-300),
                "LevelMatcher f64 state drifted from C++");
    require(sameBits(st.heldTarget, rs.heldTarget) && st.targetHold == rs.targetHold
                && st.targetHoldSamples == rs.targetHoldSamples
                && sameBits(st.analysisCoefficient, rs.analysisCoefficient)
                && sameBits(st.gainCoefficient, rs.gainCoefficient)
                && std::bit_cast<std::uint64_t>(st.sampleRate) == std::bit_cast<std::uint64_t>(rs.sampleRate),
            "LevelMatcher coefficients or hold state differ from C++");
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
}
} // namespace

int main() {
    static_assert(sizeof(YyLevelMatcher) == 56, "YyLevelMatcher layout differs from the Rust struct");
    static_assert(sizeof(yinyeng::LevelMatcher) == sizeof(YyLevelMatcher), "C++ LevelMatcher layout changed");
    testLevelMatcherParity();
    testNullPointersAreNoOps();
    std::cout << "PASS: Rust port f32 outputs match C++ bit for bit\n";
    return 0;
}
