#pragma once

#include "DSP/HarmonicEngine.h"
#include "DSP/LevelMatcher.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace yinyeng {

struct Parameters {
    float yin = 0.0f;
    float yang = 0.0f;
    float inputDb = 0.0f;
    float mix = 1.0f;
    float outputDb = 0.0f;
    bool autoGain = true;
    bool bypass = false;
    // Wave 4 analog finish (dynamic HF damping + gated noise floor).
    bool analogFinish = false;
    // Antiderivative antialiasing for the analytic YIN/YANG shapers. Leaves
    // the WDF circuit residual and every public parameter untouched.
    bool antialias = true;
};

class Processor {
public:
    Processor();
    // hostSampleRate distinguishes a real high-rate host from the internal
    // oversampling rate used by a quality path. When omitted, the processing
    // rate is treated as the host rate (the standalone DSP/test case).
    void prepare(double sampleRate, std::size_t maxBlockSize,
                 double hostSampleRate = 0.0);
    void reset();
    void setParameters(const Parameters& parameters);
    const Parameters& getParameters() const noexcept { return parameters; }
    double getSampleRate() const noexcept { return sampleRate; }
    float getAutoGainCompensationDb() const noexcept { return levelMatcher.compensationDb(); }

    void processStereo(float* left, float* right, std::size_t numSamples);

    // Circuit-tolerance detune for the right-channel YANG path. factor == 1
    // keeps both channels identical; values like 1.045 emulate the component
    // spread of a real stereo unit. Mono renders are unaffected.
    void setStereoComponentTolerance(float factor) noexcept;

    // Wave 4 analog finish stage (dynamic HF damping + deterministic noise
    // floor), applied to the wet residual only. Off by default; the default
    // behaviour is bit-identical to the pre-finish processor.
    void setAnalogFinish(bool enable) noexcept { analogFinish = enable; }
    bool getAnalogFinish() const noexcept { return analogFinish; }

private:
    struct LinearSmoother {
        void setCurrentAndTarget(float value) noexcept;
        void setTarget(float value, std::size_t rampSamples) noexcept;
        float next() noexcept;

        float current = 0.0f;
        float target = 0.0f;
        float step = 0.0f;
        std::size_t remaining = 0;
    };

    struct SmoothedParameters {
        float yin = 0.0f;
        float yang = 0.0f;
        float inputGain = 1.0f;
        float mix = 1.0f;
        float outputGain = 1.0f;
    };

    struct ShapedSample {
        float dry = 0.0f;
        float wet = 0.0f;
    };

    void initializeSmoothers() noexcept;
    SmoothedParameters nextSmoothedParameters() noexcept;
    ShapedSample shapeChannel(float input,
                              int channel,
                              const SmoothedParameters& smoothed,
                              float sagGain) noexcept;
    static float dbToGain(float db) noexcept;

    struct ShapingState {
        float lowpass = 0.0f;
        float harmonicDriveLowpass = 0.0f;
        float fastEnvelope = 0.0f;
        float slowEnvelope = 0.0f;
        // Wave 2-b transformer flux state: leaky core-flux integrator over the
        // low band plus a DC blocker for its saturated waveform. Zero on reset
        // keeps renders deterministic and digital silence bit-silent.
        float flux = 0.0f;
        float fluxDcBlock = 0.0f;
        // Wave 4 finish state: dynamic HF damping one-pole over the residual
        // and a fixed-seed noise generator. Exact zeros keep digital silence
        // bit-silent even with the finish enabled.
        float finishLowpass = 0.0f;
        std::uint32_t noiseState = 0;
    };

    Parameters parameters;
    std::array<HarmonicEngine, 2> harmonicEngines;
    std::array<ShapingState, 2> shapingStates;
    LevelMatcher levelMatcher;
    double sampleRate = 48000.0;
    float lowpassCoefficient = 0.0f;
    float harmonicDriveLowpassCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
    float slowEnvelopeAttackCoefficient = 0.0f;
    // Wave 2-b flux integrator coefficients, precomputed in prepare(): leak
    // (winding loss), DC block for the saturated flux waveform, and the
    // per-sample integration step 1/fs which makes the response sample-rate
    // and oversampling invariant.
    float fluxLeakCoefficient = 0.0f;
    float fluxBlockCoefficient = 0.0f;
    float fluxSampleScale = 0.0f;
    std::size_t smoothingSamples = 480;
    bool smoothersInitialized = false;
    // Power-supply sag: a slow stereo-linked one-pole of the input magnitude
    // gently attenuates the generated harmonic residual at hot levels, the
    // way a valve rectifier sags under load. Fixed internal behaviour; no
    // public parameter, dry path and level matcher untouched.
    float sagEnvelope = 0.0f;
    float sagCoefficient = 0.0f;
    // Wave 4 finish: one-pole coefficient at the open cutoff plus the log
    // ratio toward the damped cutoff, precomputed in prepare().
    float finishOpenCoefficient = 0.0f;
    float finishCutoffLogRatio = 0.0f;
    bool analogFinish = false;
    float cachedInputDb = 0.0f;
    float cachedOutputDb = 0.0f;
    float inputGainTarget = 1.0f;
    float outputGainTarget = 1.0f;
    LinearSmoother yinSmoother;
    LinearSmoother yangSmoother;
    LinearSmoother inputGainSmoother;
    LinearSmoother mixSmoother;
    LinearSmoother outputGainSmoother;
};

} // namespace yinyeng
