#pragma once

#include "DSP/HarmonicEngine.h"
#include "DSP/JilesAthertonTape.h"
#include "DSP/LevelMatcher.h"
#include "DSP/YangCompressor.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace yinyeng {

// Bound a host quality path's output after it downsamples the internal
// render. Reconstruction filters can ring slightly above a core sample peak;
// this shared helper keeps the plug-in boundary on the commercial 0.98 output
// ceiling while passing already-bounded material through untouched.
float applyOutputCeiling(float value) noexcept;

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
    // 역린 (Punish): fixed extra drive into the harmonic branch, made up on its residual; dry untouched.
    bool punish = false;
    // Antiderivative antialiasing for the analytic YIN/YANG shapers. Leaves
    // the WDF circuit residual and every public parameter untouched.
    bool antialias = true;
};

class Processor {
public:
    Processor();
    void prepare(double sampleRate, std::size_t maxBlockSize);
    void reset();
    void setParameters(const Parameters& parameters);
    const Parameters& getParameters() const noexcept { return parameters; }
    double getSampleRate() const noexcept { return sampleRate; }
    float getAutoGainCompensationDb() const noexcept { return levelMatcher.compensationDb(); }

    void processStereo(float* left, float* right, std::size_t numSamples);
    // Advance automation and thermal drift while the silent signal path rests.
    void skipSilence(std::size_t numSamples) noexcept;

    // Circuit-tolerance detune for the right-channel YANG path. factor == 1
    // keeps both channels identical; values like 1.045 emulate the component
    // spread of a real stereo unit. Mono renders are unaffected.
    void setStereoComponentTolerance(float factor) noexcept;

    // Convenience alias for Parameters::analogFinish: writes through so
    // getParameters() reflects the flag. The next setParameters() call
    // commits the full parameter state as usual - last write wins.
    void setAnalogFinish(bool enable) noexcept {
        analogFinish = enable;
        parameters.analogFinish = enable;
        if (smoothersInitialized)
            analogFinishSmoother.setTarget(enable ? 1.0f : 0.0f, smoothingSamples);
    }

    // Test hook: gates the wave-2b flux injection so its contribution can
    // be measured in isolation. The integrator and DC-blocker states keep
    // tracking while gated. Not a public parameter.
    void setFluxStageEnabled(bool enable) noexcept { fluxStageEnabled = enable; }

    // Take over the program-tracking state (envelopes, auto gain, DC blockers)
    // of the audible quality path, so a freshly primed path joins the
    // crossfade at the same level instead of from silence.
    void copyProgramStateFrom(const Processor& other) noexcept {
        levelMatcher.copyStateFrom(other.levelMatcher);
        yangCompressor.copyStateFrom(other.yangCompressor);
        for (std::size_t channel = 0; channel < harmonicEngines.size(); ++channel)
            harmonicEngines[channel].copyStateFrom(other.harmonicEngines[channel]);
        for (std::size_t channel = 0; channel < shapingStates.size(); ++channel) {
            shapingStates[channel].fastEnvelope = other.shapingStates[channel].fastEnvelope;
            shapingStates[channel].slowEnvelope = other.shapingStates[channel].slowEnvelope;
            shapingStates[channel].lowEnvelope = other.shapingStates[channel].lowEnvelope;
            shapingStates[channel].fluxDcBlock = other.shapingStates[channel].fluxDcBlock;
            shapingStates[channel].finishLowpass = other.shapingStates[channel].finishLowpass;
            shapingStates[channel].finishActive = other.shapingStates[channel].finishActive;
        }
        sagEnvelope = other.sagEnvelope;
        tapeEnvelope = other.tapeEnvelope;
        linkedDriveMagnitude = other.linkedDriveMagnitude;
        // Without the tape magnetisation a switch at hot output restarts the hysteresis cold.
        for (std::size_t channel = 0; channel < tapeStages.size(); ++channel)
            for (std::size_t branch = 0; branch < tapeStages[channel].size(); ++branch)
                tapeStages[channel][branch].copyStateFrom(other.tapeStages[channel][branch]);
    }

    // Left wet tape remanence (the dry tape idles at Mix 1), exposed so tests can verify a quality-path takeover carries it.
    double getTapeMagnetisation() const noexcept { return tapeStages[0][1].getIrreversibleMagnetisation(); }

private:
    friend struct DspTestAccess;
    struct LinearSmoother {
        void setCurrentAndTarget(float value) noexcept;
        void setTarget(float value, std::size_t rampSamples) noexcept;
        float next() noexcept;
        bool settled() const noexcept { return remaining == 0; }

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
        float punishGain = 1.0f;
        float analogFinishMix = 0.0f;
    };

    struct ShapedSample {
        float dry = 0.0f;
        float wet = 0.0f;
        // Magnitude of the signal handed to the harmonic engine this sample.
        // The processor takes the maximum across channels and returns it, one
        // sample later, as the shared program magnitude both engines use, so
        // the pair cannot drift apart in harmonic density.
        float driveMagnitude = 0.0f;
    };

    void initializeSmoothers() noexcept;
    SmoothedParameters nextSmoothedParameters() noexcept;
    template <bool YinActive, bool YangActive>
    ShapedSample shapeChannel(float input,
                              int channel,
                              const SmoothedParameters& smoothed,
                              float invPunishGain,
                              float sagGain) noexcept;
    template <bool YinActive, bool YangActive>
    void shapeStereo(float inputL, float inputR,
                     const SmoothedParameters& smoothed,
                     float invPunishGain, float sagGain,
                     ShapedSample& outL, ShapedSample& outR) noexcept;
    template <bool YinActive, bool YangActive, bool TapeOn>
    void processSettledLoop(float* left, float* right, std::size_t numSamples,
                            bool mono, const SmoothedParameters& smoothed) noexcept;
    void processIdleSettledLoop(float* left, float* right, std::size_t numSamples,
                                bool mono, const SmoothedParameters& smoothed) noexcept;
    void clearTape(std::size_t activeChannels) noexcept;
    void updateTapeLowpass(std::size_t channel, float dry, float wet, float gain,
                           float compensationGain) noexcept;
    static float dbToGain(float db) noexcept;

    struct ShapingState {
        float lowpass = 0.0f;
        // Second-order Butterworth drive pre-filter state (transposed
        // direct-form II): 12 dB/oct of ultrasonic rejection into the
        // nonlinear branch, twice the former one-pole slope.
        float driveLpZ1 = 0.0f;
        float driveLpZ2 = 0.0f;
        // Output-stage bandwidth limit (plate/transformer rolloff) applied
        // to the generated residual only; the dry path stays full-band.
        float plateLowpass = 0.0f;
        // Low part of the residual, added back once for bass weight; residualSub is the part below it that is left out.
        float residualLow = 0.0f;
        float residualSub = 0.0f;
        float fastEnvelope = 0.0f;
        float slowEnvelope = 0.0f;
        // Envelope of the low band alone; against slowEnvelope it says how much of the input is bass.
        float lowEnvelope = 0.0f;
        // Wave 2-b transformer flux state: leaky core-flux integrator over the
        // low band plus a DC blocker for its saturated waveform. Zero on reset
        // keeps renders deterministic and digital silence bit-silent.
        float flux = 0.0f;
        float fluxDcBlock = 0.0f;
        // Wave 4 finish state: dynamic HF damping one-pole over the residual
        // and a fixed-seed noise generator. Exact zeros keep digital silence
        // bit-silent even with the finish enabled.
        float finishLowpass = 0.0f;
        bool finishActive = false;
        // Post-tape HF damping lowpass per branch, so dry and wet keep separate paths into the mix.
        float tapeDryLowpass = 0.0f;
        float tapeWetLowpass = 0.0f;
        std::uint32_t noiseState = 0;
        bool residualAtRest = true;
        std::uint32_t silentSamples = 0;
        float silenceGain = 1.0f;
    };

    Parameters parameters;
    std::array<HarmonicEngine, 2> harmonicEngines;
    std::array<ShapingState, 2> shapingStates;
    LevelMatcher levelMatcher;
    // One instance for both channels so YANG compression cannot shift the stereo image.
    YangCompressor yangCompressor;
    double sampleRate = 48000.0;
    std::uint32_t silenceHoldSamples = 0;
    float silenceFadeCoefficient = 0.0f;
    float silenceRiseStep = 0.0f;
    float lowpassCoefficient = 0.0f;
    // Second-order Butterworth drive pre-filter coefficients, computed in
    // prepare() from the same adaptive cutoff law the one-pole used.
    float driveLpB0 = 0.0f;
    float driveLpB1 = 0.0f;
    float driveLpB2 = 0.0f;
    float driveLpA1 = 0.0f;
    float driveLpA2 = 0.0f;
    float plateLowpassCoefficient = 0.0f;
    float lowResidualCoefficient = 0.0f;
    float subResidualCoefficient = 0.0f;
    float envelopeAttackCoefficient = 0.0f;
    float envelopeReleaseCoefficient = 0.0f;
    float slowEnvelopeAttackCoefficient = 0.0f;
    // Wave 2-b flux integrator coefficients, precomputed in prepare(): leak
    // (winding loss) and DC block for the saturated flux waveform. The leaky
    // lowpass carries unity DC gain at every rate, so no extra 1/fs depth
    // factor is applied - that made the low band 6 dB quieter per
    // oversampling doubling.
    float fluxLeakCoefficient = 0.0f;
    float fluxBlockCoefficient = 0.0f;
    std::size_t smoothingSamples = 480;
    bool smoothersInitialized = false;
    // Power-supply sag: a 120 Hz stereo-linked one-pole follower (time constant
    // about 1.3 ms) of the input magnitude gently attenuates the generated
    // harmonic residual at hot levels, the way a valve rectifier sags under
    // load. Fixed internal behaviour; no public parameter, dry path and level
    // matcher untouched.
    float sagEnvelope = 0.0f;
    // Tape per channel and branch ([channel][dry, wet]) so dry and wet keep separate paths into the mix.
    std::array<std::array<JilesAthertonTape, 2>, 2> tapeStages;
    // Stereo-linked tape level follower: loud highs dull on top of the hysteresis, the self-erasure loss.
    float tapeEnvelope = 0.0f;
    float tapeAttackCoefficient = 0.0f;
    float tapeReleaseCoefficient = 0.0f;
    float tapeDampedCoefficient = 0.0f;
    float sagCoefficient = 0.0f;
    // Shared program magnitude for both harmonic engines: the previous
    // sample's stereo maximum of ShapedSample::driveMagnitude. Zero on reset.
    float linkedDriveMagnitude = 0.0f;
    // Cache for the shared thermal-drift evaluation: identical stereo
    // engines count from the same reset point, so the two sinusoids are
    // evaluated at 64-sample block edges and interpolated between them.
    // reset() clears it because the slope also depends on the sample rate.
    std::uint64_t driftCacheBlock = std::numeric_limits<std::uint64_t>::max();
    double driftCacheStart = 1.0;
    double driftCacheStep = 0.0;
    // Wave 4 finish: one-pole coefficient at the open cutoff plus the log
    // ratio toward the damped cutoff, precomputed in prepare().
    float finishOpenCoefficient = 0.0f;
    float finishCutoffLogRatio = 0.0f;
    float finishNoiseAmplitude = 0.0f;
    bool analogFinish = false;
    bool fluxStageEnabled = true;
    float cachedInputDb = 0.0f;
    float cachedOutputDb = 0.0f;
    float inputGainTarget = 1.0f;
    float outputGainTarget = 1.0f;
    LinearSmoother yinSmoother;
    LinearSmoother yangSmoother;
    LinearSmoother inputGainSmoother;
    LinearSmoother mixSmoother;
    LinearSmoother outputGainSmoother;
    LinearSmoother punishSmoother;
    LinearSmoother analogFinishSmoother;
};

} // namespace yinyeng
