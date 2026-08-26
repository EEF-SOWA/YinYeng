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
    active.oversampling = 4;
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
                                  yinyeng::YinAlgorithm::sineShape }) {
        active.yinAlgorithm = algorithm;
        processor.reset();
        processor.setParameters(active);
        left = original;
        right = original;
        processor.processStereo(left.data(), right.data(), n);
        require(std::isfinite(rms(left)) && rms(left) > 0.01f,
                "Yin algorithm variant produced invalid RMS");
    }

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
    invalid.oversampling = 8;
    processor.setParameters(invalid);
    const auto normalized = processor.getParameters();
    require(normalized.inputTrimDb == 0.0f, "non-finite input trim was not sanitized");
    require(normalized.yinEffect == 1.0f && normalized.yinCurve == -1.0f,
            "Yin parameter bounds were not enforced");
    require(normalized.tapeBias == 0.0f && normalized.outputTrimDb == -24.0f,
            "tape/output parameter sanitization failed");
    require(normalized.dryWet == 0.0f && normalized.oversampling == 4,
            "mix/oversampling parameter bounds were not enforced");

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

    std::vector<float> impulse(n, 0.0f), highFrequency(n, 0.0f), oversampled2x, oversampled4x;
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
    stress.oversampling = 4;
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

    stress.oversampling = 2;
    processor.reset();
    processor.setParameters(stress);
    oversampled2x = original;
    auto oversampled2xRight = original;
    processor.processStereo(oversampled2x.data(), oversampled2xRight.data(), n);
    stress.oversampling = 4;
    processor.reset();
    processor.setParameters(stress);
    oversampled4x = original;
    auto oversampled4xRight = original;
    processor.processStereo(oversampled4x.data(), oversampled4xRight.data(), n);
    float oversamplingDifference = 0.0f;
    for (std::size_t i = 0; i < n; ++i)
        oversamplingDifference = std::max(oversamplingDifference,
                                          std::abs(oversampled2x[i] - oversampled4x[i]));
    require(oversamplingDifference > 1.0e-7f && oversamplingDifference < 2.0f,
            "2x/4x oversampling paths are not distinct and bounded");

    std::cout << "PASS: DSP smoke, safety, multiband, oversampling, stereo, algorithm, bounds, block and stress tests\n";
    return EXIT_SUCCESS;
}
