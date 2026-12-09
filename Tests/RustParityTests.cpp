// Parity of the Rust port (rust/yinyeng-dsp-ffi) against the C++ DSP classes, in one
// process on the same inputs: coefficients and history bit exact, f32 outputs within
// 1 ulp, recursive f64 state within kStateRelTolerance (policy below).
#include "DSP/LevelMatcher.h"
#include "DSP/OddOrderShaper.h"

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
// ~1e-14 relative and an f32 output by 1 ulp (seen: 43 of 42000 OddOrderShaper samples on
// slow loud input; 0 with -ffp-contract=off), so those are the tolerances.
constexpr double kStateRelTolerance = 1.0e-12;

// Same bits, or neighbouring floats of one sign; never crosses zero, NaN or infinity.
bool withinOneUlp(float a, float b) noexcept {
    if (sameBits(a, b))
        return true;
    if (!std::isfinite(a) || !std::isfinite(b) || std::signbit(a) != std::signbit(b))
        return false;
    const auto ia = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(a));
    const auto ib = static_cast<std::int64_t>(std::bit_cast<std::int32_t>(b));
    return std::abs(ia - ib) <= 1;
}

void requireStateMatches(const yinyeng::LevelMatcher& ref, const YyLevelMatcher& rs) {
    // Same field order and types as the header struct (sizes checked in main).
    const auto st = std::bit_cast<YyLevelMatcher>(ref);
    for (const auto [a, b] : { std::pair { st.dryEnergy, rs.dryEnergy }, std::pair { st.wetEnergy, rs.wetEnergy },
                               std::pair { st.gain, rs.gain } })
        require(std::abs(a - b) <= kStateRelTolerance * std::max(std::abs(a), 1.0e-300),
                "LevelMatcher f64 state drifted from C++");
    require(withinOneUlp(st.heldTarget, rs.heldTarget) && st.targetHold == rs.targetHold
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
                require(withinOneUlp(gains[i], ref.processGain(enabled)), "LevelMatcher gain differs from C++ by more than 1 ulp");
            }
            pos += n;
            requireStateMatches(ref, rs);
        }
        require(withinOneUlp(static_cast<float>(rs.gain), ref.currentGain()), "LevelMatcher final gain differs");
        require(withinOneUlp(yy_level_matcher_compensation_db(&rs), ref.compensationDb()),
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
            require(withinOneUlp(g, refCopy.processGain(true)), "LevelMatcher gain differs after copyState");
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
        // where a 1-ulp antiderivative difference is amplified most.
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
            require(withinOneUlp(out[i], ref.process(x[i], env[i], antialias)), "OddOrderShaper output differs from C++ by more than 1 ulp");
        pos += n;
        require(std::bit_cast<std::uint64_t>(std::bit_cast<YyOddOrderShaper>(ref).lastInput)
                    == std::bit_cast<std::uint64_t>(rs.lastInput),
                "OddOrderShaper history differs from C++ by more than 1 ulp");
    }

    yinyeng::OddOrderShaper refCopy;
    refCopy.copyStateFrom(ref);
    YyOddOrderShaper rsCopy;
    yy_odd_order_shaper_init(&rsCopy);
    yy_odd_order_shaper_copy_state(&rsCopy, &rs);
    float y = 0.0f;
    yy_odd_order_shaper_process_block(&rsCopy, &x[5], &env[5], &y, 1, true);
    require(withinOneUlp(y, refCopy.process(x[5], env[5])), "OddOrderShaper differs after copyState");

    ref.reset();
    yy_odd_order_shaper_reset(&rs);
    require(rs.lastInput == 0.0, "OddOrderShaper reset left history");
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
}
} // namespace

int main() {
    static_assert(sizeof(YyLevelMatcher) == 56, "YyLevelMatcher layout differs from the Rust struct");
    static_assert(sizeof(yinyeng::LevelMatcher) == sizeof(YyLevelMatcher), "C++ LevelMatcher layout changed");
    static_assert(sizeof(yinyeng::OddOrderShaper) == sizeof(YyOddOrderShaper), "C++ OddOrderShaper layout changed");
    testLevelMatcherParity();
    testOddOrderShaperParity();
    testNullPointersAreNoOps();
    std::cout << "PASS: Rust port matches C++ (f32 outputs within 1 ulp)\n";
    return 0;
}
