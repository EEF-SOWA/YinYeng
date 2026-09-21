// Gate for the vendored shared DSP core (third_party/eon_dsp).
//
// The core is synced with tools/sync_eon_dsp.sh and its source commit is
// recorded in third_party/eon_dsp/REVISION. This target exists for two
// reasons:
//   1. Compile gate — every vendored header must build against YinYeng's
//      toolchain and warning flags, so a core update cannot silently rot.
//   2. Numerical contract — the ADAA-2 degenerate window at a turning point
//      must be answered by the expansion-consistent average rather than the
//      raw direct residual, and the antialiased shaper must measurably reduce
//      folded-harmonic energy relative to the direct evaluation. That is the
//      behaviour YinYeng's own antialiasResidual adopts from this core.

#include "Dsp/Adaa.h"
#include "Dsp/Measure.h"
#include "Dsp/Oversampling.h"
#include "Dsp/Rng.h"
#include "Dsp/RtGuard.h"
#include "Dsp/Solvers.h"
#include "Dsp/Stages.h"
#include "Dsp/Transformer.h"
#include "Dsp/Triode.h"
#include "Dsp/Wdf.h"
#include "Dsp/Zdf.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// A turning point crossed inside one sample interval: the newest input has
// returned to the value it held two samples back, so the outer span of the
// ADAA-2 window is essentially zero. Answering this with the raw direct
// residual is the alias leak the updated core removes.
void testDegenerateWindowIsAveraged() {
    eon::SoftClipSat shaper;
    shaper.reset();
    (void) shaper.process(0.8f);  // two samples back
    (void) shaper.process(0.9f);  // one sample back
    const float value = shaper.process(0.8f);  // newest, equal to the oldest

    const auto rawNewest = static_cast<float>(eon::SoftClip::f(0.8));
    const auto previous = static_cast<float>(eon::SoftClip::f(0.9));
    const auto endpointMean = 0.5f * (rawNewest + previous);
    const auto lower = std::min(rawNewest, previous);
    const auto upper = std::max(rawNewest, previous);

    require(std::isfinite(value), "degenerate ADAA-2 window produced a non-finite value");
    require(value >= lower - 1.0e-6f && value <= upper + 1.0e-6f,
            "degenerate ADAA-2 window left the residual's endpoint bracket");
    require(std::abs(value - endpointMean) < 5.0e-3f,
            "degenerate ADAA-2 window drifted away from the endpoint mean");
    require(std::abs(value - rawNewest) > 1.0e-3f,
            "degenerate ADAA-2 window returned the raw direct residual");

    std::cout << "degenerate window: value=" << value
              << " rawNewest=" << rawNewest
              << " endpointMean=" << endpointMean << '\n';
}

// The point of antialiasing. SoftClip is a cubic, so a drive tone at f only
// produces f and 3f. The 3f component is what folds: at 11 kHz it lands on
// 48 - 33 = 15 kHz, and at 13 kHz it lands on 48 - 39 = 9 kHz. Neither target
// is a legitimate harmonic of its drive tone, so each bin is pure alias. The
// antialiased path must push those folded components well below the direct
// evaluation.
void testAdaa2ReducesFoldedAlias() {
    constexpr double sampleRate = 48000.0;
    constexpr double amplitude = 0.99;

    eon::SoftClipSat antialiased;
    antialiased.reset();
    auto direct = [](float x) { return static_cast<float>(eon::SoftClip::f(x)); };
    auto shaped = [&antialiased](float x) { return antialiased.process(x); };

    double worstRatio = 0.0;
    const std::pair<double, double> cases[] = {
        { 11000.0, 15000.0 },
        { 13000.0, 9000.0 },
    };
    for (const auto& [drive, aliasFreq] : cases) {
        const auto directMag = eon::measure::foldedMagAt(
            direct, drive, aliasFreq, amplitude, sampleRate);
        antialiased.reset();
        const auto adaaMag = eon::measure::foldedMagAt(
            shaped, drive, aliasFreq, amplitude, sampleRate);
        const auto ratio = adaaMag / directMag;
        worstRatio = std::max(worstRatio, ratio);
        std::cout << "drive " << drive << " Hz folded at " << aliasFreq
                  << " Hz: direct=" << directMag << " adaa2=" << adaaMag
                  << " ratio=" << ratio << '\n';
    }

    require(worstRatio < 0.5,
            "ADAA-2 did not reduce folded-harmonic energy by at least 6 dB");
}

// Upsampling and downsampling keep separate delay histories in the updated
// core; a DC round trip must therefore settle back to its input instead of
// drifting or alternating.
void testOversamplerRoundTripsDc() {
    eon::Oversampler oversampler;
    oversampler.setStages(2);
    oversampler.prepare(256);
    oversampler.reset();

    constexpr int blockSize = 256;
    constexpr float dc = 0.5f;
    std::vector<float> in(static_cast<std::size_t>(blockSize), dc);
    std::vector<float> mid(static_cast<std::size_t>(blockSize) * 4u, 0.0f);
    std::vector<float> out(static_cast<std::size_t>(blockSize), 0.0f);

    for (int block = 0; block < 64; ++block) {
        oversampler.up(in.data(), blockSize, mid.data());
        oversampler.down(mid.data(), out.data(), blockSize);
    }

    float mean = 0.0f;
    for (const auto sample : out) {
        require(std::isfinite(sample), "oversampler round trip produced a non-finite sample");
        mean += sample;
    }
    mean /= static_cast<float>(out.size());
    require(std::abs(mean - dc) < 1.0e-3f,
            "oversampler DC round trip did not settle to its input");
    require(std::isfinite(oversampler.latencySamples()),
            "oversampler reported a non-finite latency");
}

void testRngIsDeterministicPerSeed() {
    eon::Rng a(1234ull);
    eon::Rng b(1234ull);
    eon::Rng c(4321ull);
    bool identical = true;
    bool differs = false;
    for (int i = 0; i < 256; ++i) {
        const auto x = a.next();
        const auto y = b.next();
        const auto z = c.next();
        require(x >= 0.0 && x < 1.0, "Rng::next left [0, 1)");
        identical = identical && (x == y);
        differs = differs || (x != z);
    }
    require(identical, "Rng is not reproducible for an identical seed");
    require(differs, "Rng ignores its seed");
}

void testLambertW0RoundTrip() {
    for (const double x : { 1.0e-6, 0.5, 1.0, 10.0, 1.0e6 }) {
        const auto w = eon::lambertW0log(std::log(x));
        const auto reconstructed = w * std::exp(w);
        require(std::isfinite(w), "lambertW0log returned a non-finite value");
        require(std::abs(reconstructed - x) <= 1.0e-9 * x,
                "lambertW0log does not invert x*exp(x)");
    }
}

void testDcBlockerKeepsSilenceSilent() {
    eon::DCBlocker blocker;
    blocker.prepare(48000.0, 18.0);
    blocker.reset();
    for (int i = 0; i < 4096; ++i) {
        const auto y = blocker.process(0.0f);
        require(y == 0.0f, "DCBlocker is not exactly silent at digital silence");
    }
}
}  // namespace

int main() {
    testDegenerateWindowIsAveraged();
    testAdaa2ReducesFoldedAlias();
    testOversamplerRoundTripsDc();
    testRngIsDeterministicPerSeed();
    testLambertW0RoundTrip();
    testDcBlockerKeepsSilenceSilent();
    std::cout << "EonCoreTests passed\n";
    return EXIT_SUCCESS;
}
