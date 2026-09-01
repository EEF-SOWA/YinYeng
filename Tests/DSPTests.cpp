#include "DSP/YinYengDSP.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

float rms(const std::vector<float>& values) {
    double sum = 0.0;
    for (const auto value : values) sum += static_cast<double>(value) * value;
    return static_cast<float>(std::sqrt(sum / std::max<std::size_t>(1, values.size())));
}

float toneMagnitude(const std::vector<float>& values, std::size_t start,
                    std::size_t count, float frequency, float sampleRate) {
    double real = 0.0;
    double imaginary = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto phase = 2.0 * 3.14159265358979323846 * frequency
                         * static_cast<double>(i) / sampleRate;
        real += static_cast<double>(values[start + i]) * std::cos(phase);
        imaginary -= static_cast<double>(values[start + i]) * std::sin(phase);
    }
    return static_cast<float>(2.0 * std::sqrt(real * real + imaginary * imaginary)
                              / static_cast<double>(count));
}

float mean(const std::vector<float>& values, std::size_t start, std::size_t count) {
    double sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) sum += values[start + i];
    return static_cast<float>(sum / static_cast<double>(count));
}
}

int main() {
    constexpr std::size_t n = 4096;
    std::vector<float> left(n), right(n), original(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto t = static_cast<float>(i) / 48000.0f;
        original[i] = 0.25f * std::sin(2.0f * 3.14159265f * 220.0f * t)
                    + 0.08f * std::sin(2.0f * 3.14159265f * 1700.0f * t);
        left[i] = right[i] = original[i];
    }

    yinyeng::Processor processor;
    processor.prepare(48000.0, n);
    yinyeng::Parameters bypass;
    bypass.dryWet = 1.0f;
    processor.setParameters(bypass);
    processor.processStereo(left.data(), right.data(), n);
    require(rms(left) > 0.01f, "bypass signal was lost");
    require(rms(left) < 0.4f, "bypass signal gain is unstable");
    float bypassError = 0.0f;
    for (std::size_t i = 0; i < n; ++i) bypassError = std::max(bypassError, std::abs(left[i] - original[i]));
    require(bypassError < 1.0e-6f, "bypass is not sample-accurate");
    for (std::size_t i = 100; i < n; ++i)
        require(std::isfinite(left[i]) && std::isfinite(right[i]), "bypass produced a non-finite sample");

    left = original;
    right = original;
    yinyeng::Parameters active;
    active.yinEffect = 0.8f;
    active.yinCurve = 0.65f;
    active.yangDrive = 0.65f;
    active.yangMix = 0.7f;
    active.tapeDrive = 0.45f;
    active.tapeMix = 0.6f;
    active.multiband = true;
    processor.setParameters(active);
    processor.processStereo(left.data(), right.data(), n);
    require(rms(left) > 0.01f, "active processing silenced the signal");
    require(rms(left) < 2.0f, "active processing became unstable");
    for (std::size_t i = 0; i < n; ++i) {
        require(std::isfinite(left[i]) && std::isfinite(right[i]), "active processing produced a non-finite sample");
        require(std::abs(left[i]) <= 4.0f && std::abs(right[i]) <= 4.0f, "output safety clamp failed");
        require(std::abs(left[i] - right[i]) < 1.0e-5f, "stereo channels diverged for identical input");
    }

    for (const auto algorithm : { yinyeng::DistortionAlgorithm::softClip,
                                  yinyeng::DistortionAlgorithm::waveFold,
                                  yinyeng::DistortionAlgorithm::bitCrush,
                                  yinyeng::DistortionAlgorithm::rectify }) {
        active.yangAlgorithm = algorithm;
        processor.setParameters(active);
        left = original;
        right = original;
        processor.processStereo(left.data(), right.data(), n);
        require(std::isfinite(rms(left)), "algorithm variant produced invalid RMS");
    }

    active.yangAlgorithm = yinyeng::DistortionAlgorithm::softClip;
    for (const auto algorithm : { yinyeng::YinAlgorithm::softSaturation,
                                  yinyeng::YinAlgorithm::cubic,
                                  yinyeng::YinAlgorithm::sineShape,
                                  yinyeng::YinAlgorithm::chebyshev3 }) {
        active.yinAlgorithm = algorithm;
        processor.setParameters(active);
        processor.reset();
        left = original;
        right = original;
        processor.processStereo(left.data(), right.data(), n);
        require(std::isfinite(rms(left)) && rms(left) > 0.01f,
                "Yin algorithm variant produced invalid RMS");
    }

    // Every Yin curve, including Chebyshev III, must remain odd symmetric.
    active.yinAlgorithm = yinyeng::YinAlgorithm::chebyshev3;
    active.yinEffect = 1.0f;
    active.yinCurve = 0.0f;
    active.yangDrive = 0.0f;
    active.tapeDrive = 0.0f;
    processor.setParameters(active);
    processor.reset();
    std::vector<float> positive(n, 0.25f), negative(n, -0.25f);
    auto positiveRight = positive;
    auto negativeRight = negative;
    processor.processStereo(positive.data(), positiveRight.data(), n);
    processor.setParameters(active);
    processor.reset();
    processor.processStereo(negative.data(), negativeRight.data(), n);
    for (std::size_t i = 256; i < n; ++i)
        require(std::abs(positive[i] + negative[i]) < 1.0e-5f,
                "Chebyshev III introduced even-order asymmetry");

    // The Yin body path is stateful, but must still remain odd-symmetric. Run
    // each polarity from identical reset state so any even-order leak is visible.
    yinyeng::Parameters bodyOnly;
    bodyOnly.tapeDrive = 1.0f;
    bodyOnly.tapeMix = 1.0f;
    processor.setParameters(bodyOnly);
    processor.reset();
    positive.assign(n, 0.25f);
    positiveRight = positive;
    processor.processStereo(positive.data(), positiveRight.data(), n);
    processor.setParameters(bodyOnly);
    processor.reset();
    negative.assign(n, -0.25f);
    negativeRight = negative;
    processor.processStereo(negative.data(), negativeRight.data(), n);
    for (std::size_t i = 256; i < n; ++i)
        require(std::abs(positive[i] + negative[i]) < 1.0e-5f,
                "Yin body introduced even-order asymmetry");

    active.yinEffect = 0.8f;
    active.yinCurve = 0.65f;
    active.yinAlgorithm = yinyeng::YinAlgorithm::softSaturation;
    active.yangDrive = 0.65f;
    active.tapeDrive = 0.45f;
    processor.reset();
    active.multiband = false;
    active.yangAlgorithm = yinyeng::DistortionAlgorithm::softClip;
    processor.setParameters(active);
    left = original;
    processor.processStereo(left.data(), left.data(), n);
    require(std::isfinite(rms(left)) && rms(left) > 0.01f, "mono aliasing path failed");

    yinyeng::Parameters invalid;
    invalid.inputTrimDb = std::numeric_limits<float>::quiet_NaN();
    invalid.yinEffect = 2.0f;
    invalid.yinCurve = -2.0f;
    invalid.tapeBias = std::numeric_limits<float>::infinity();
    invalid.outputTrimDb = -100.0f;
    invalid.dryWet = -1.0f;
    processor.setParameters(invalid);
    const auto normalized = processor.getParameters();
    require(normalized.inputTrimDb == 0.0f, "non-finite input trim was not sanitized");
    require(normalized.yinEffect == 1.0f && normalized.yinCurve == -1.0f,
            "Yin parameter bounds were not enforced");
    require(normalized.tapeBias == 0.0f && normalized.outputTrimDb == -24.0f,
            "tape/output parameter sanitization failed");
    require(normalized.dryWet == 0.0f, "mix parameter bounds were not enforced");

    yinyeng::Processor wholeBlock;
    yinyeng::Processor splitBlocks;
    wholeBlock.prepare(48000.0, n);
    splitBlocks.prepare(48000.0, n);
    wholeBlock.setParameters(active);
    splitBlocks.setParameters(active);
    auto wholeL = original;
    auto wholeR = original;
    auto splitL = original;
    auto splitR = original;
    wholeBlock.processStereo(wholeL.data(), wholeR.data(), n);
    for (std::size_t offset = 0; offset < n; offset += 257) {
        const auto blockSize = std::min<std::size_t>(257, n - offset);
        splitBlocks.processStereo(splitL.data() + offset, splitR.data() + offset, blockSize);
    }
    for (std::size_t i = 0; i < n; ++i) {
        require(std::abs(wholeL[i] - splitL[i]) < 1.0e-6f,
                "split-block processing changed the left channel");
        require(std::abs(wholeR[i] - splitR[i]) < 1.0e-6f,
                "split-block processing changed the right channel");
    }

    std::vector<float> impulse(n, 0.0f), highFrequency(n, 0.0f);
    impulse[0] = 1.0f;
    for (std::size_t i = 0; i < n; ++i)
        highFrequency[i] = 0.2f * std::sin(2.0f * 3.14159265f * 19000.0f
                                            * static_cast<float>(i) / 48000.0f);
    auto stress = active;
    stress.yinEffect = 1.0f;
    stress.yangDrive = 1.0f;
    stress.yangMix = 1.0f;
    stress.tapeDrive = 1.0f;
    stress.tapeMix = 1.0f;
    stress.multiband = true;
    processor.reset();
    processor.setParameters(stress);
    auto impulseRight = impulse;
    processor.processStereo(impulse.data(), impulseRight.data(), n);
    for (std::size_t i = 0; i < n; ++i)
        require(std::isfinite(impulse[i]) && std::abs(impulse[i]) <= 4.0f,
                "nonlinear impulse response became unstable");

    auto highFrequencyRight = highFrequency;
    processor.processStereo(highFrequency.data(), highFrequencyRight.data(), n);
    for (std::size_t i = 0; i < n; ++i)
        require(std::isfinite(highFrequency[i]) && std::abs(highFrequency[i]) <= 4.0f,
                "high-frequency nonlinear response became unstable");

    // Yang must produce measurable even harmonics for every algorithm. Analyse
    // coherent cycles after a warmup so the DC blocker and smoothing are settled.
    constexpr std::size_t analysisSize = 8192;
    constexpr std::size_t warmupSize = 24000;
    constexpr float fundamentalHz = 375.0f;
    std::vector<float> spectral(warmupSize + analysisSize);
    for (std::size_t i = 0; i < spectral.size(); ++i)
        spectral[i] = 0.25f * std::sin(2.0f * 3.14159265358979323846f * fundamentalHz
                                       * static_cast<float>(i) / 48000.0f);
    yinyeng::Parameters evenOnly;
    evenOnly.yangDrive = 0.85f;
    evenOnly.yangMix = 1.0f;
    evenOnly.dryWet = 1.0f;
    for (const auto algorithm : { yinyeng::DistortionAlgorithm::softClip,
                                  yinyeng::DistortionAlgorithm::waveFold,
                                  yinyeng::DistortionAlgorithm::bitCrush,
                                  yinyeng::DistortionAlgorithm::rectify }) {
        evenOnly.yangAlgorithm = algorithm;
        processor.setParameters(evenOnly);
        processor.reset();
        auto output = spectral;
        auto outputRight = spectral;
        processor.processStereo(output.data(), outputRight.data(), output.size());
        const auto fundamental = toneMagnitude(output, warmupSize, analysisSize,
                                               fundamentalHz, 48000.0f);
        const auto second = toneMagnitude(output, warmupSize, analysisSize,
                                          fundamentalHz * 2.0f, 48000.0f);
        require(second > fundamental * 1.0e-3f,
                "Yang algorithm did not generate a measurable second harmonic");
    }

    // A constant input should retain its dry DC level while the nonlinear delta's
    // DC contribution settles to near zero.
    constexpr std::size_t dcSize = 96000;
    std::vector<float> dc(dcSize, 0.25f);
    auto dcRight = dc;
    evenOnly.yangAlgorithm = yinyeng::DistortionAlgorithm::rectify;
    evenOnly.yangDrive = 1.0f;
    processor.setParameters(evenOnly);
    processor.reset();
    for (std::size_t offset = 0; offset < dc.size(); offset += 256) {
        const auto blockSize = std::min<std::size_t>(256, dc.size() - offset);
        processor.processStereo(dc.data() + offset, dcRight.data() + offset, blockSize);
    }
    require(std::abs(mean(dc, dc.size() - 512, 512) - 0.25f) < 2.0e-3f,
            "Yang processing left excessive DC in the nonlinear delta");

    std::cout << "PASS: DSP smoke, safety, multiband, stereo, parity, DC, bounds, block and stress tests\n";
    return EXIT_SUCCESS;
}
