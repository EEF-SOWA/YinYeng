// C ABI over the yinyeng-dsp Rust crate (rust/yinyeng-dsp-ffi). Hand-written: keep it
// in step with src/lib.rs. The caller owns every struct; nothing here allocates.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Port of yinyeng::LevelMatcher (Source/DSP/LevelMatcher.*). Same fields, same defaults after init.
typedef struct YyLevelMatcher
{
    double dryEnergy;
    double wetEnergy;
    double gain;
    float heldTarget;
    int32_t targetHold;
    int32_t targetHoldSamples;
    float analysisCoefficient;
    float gainCoefficient;
    double sampleRate;
} YyLevelMatcher;

void yy_level_matcher_init (YyLevelMatcher* state);
void yy_level_matcher_prepare (YyLevelMatcher* state, double sampleRate);
void yy_level_matcher_reset (YyLevelMatcher* state);
// Copies the running state only; dst keeps its rate-derived coefficients.
void yy_level_matcher_copy_state (YyLevelMatcher* dst, const YyLevelMatcher* src);
// Per sample i: observeEnergy(drySquared[i], wetSquared[i]) then gains[i] = processGain(enabled).
// Any null pointer makes the call a no-op.
void yy_level_matcher_process_block (YyLevelMatcher* state, const double* drySquared,
                                     const double* wetSquared, float* gains, size_t n, bool enabled);
// Returns 0 dB for a null state.
float yy_level_matcher_compensation_db (const YyLevelMatcher* state);

// Port of yinyeng::OddOrderShaper (Source/DSP/OddOrderShaper.*). Same field, same default after init.
typedef struct YyOddOrderShaper
{
    double lastInput;
} YyOddOrderShaper;

void yy_odd_order_shaper_init (YyOddOrderShaper* state);
void yy_odd_order_shaper_prepare (YyOddOrderShaper* state, double sampleRate);
void yy_odd_order_shaper_reset (YyOddOrderShaper* state);
void yy_odd_order_shaper_copy_state (YyOddOrderShaper* dst, const YyOddOrderShaper* src);
// output[i] = process(input[i], envelope[i], antialias). input and output may be the same
// buffer. Any null pointer makes the call a no-op.
void yy_odd_order_shaper_process_block (YyOddOrderShaper* state, const float* input, const float* envelope,
                                        float* output, size_t n, bool antialias);

// Port of yinyeng::JilesAthertonTape (Source/DSP/JilesAthertonTape.*). Same fields, same defaults after init.
typedef struct YyTapeBiquad
{
    double b0, b1, b2, a1, a2, s1, s2;
} YyTapeBiquad;

typedef struct YyJilesAthertonTape
{
    int32_t solver; // 0 = rk2, 1 = rk4: write only through yy_tape_set_solver
    YyTapeBiquad preEmphasis;
    YyTapeBiquad deEmphasis;
    YyTapeBiquad recordLoss;
    YyTapeBiquad recordInverse;
    YyTapeBiquad headBump;
    YyTapeBiquad gapLoss;
    YyTapeBiquad droopCompensation;
    double irreversible;
    double previousField;
    double previousValue;
    double previousAntiderivative;
    double leakCoefficient;
    double demagCoefficient;
    size_t silenceHoldSamples;
    size_t quietSamples;
    bool fresh;
} YyJilesAthertonTape;

// Also builds the shared Langevin table on first use: call it off the audio thread.
void yy_tape_init (YyJilesAthertonTape* state);
void yy_tape_prepare (YyJilesAthertonTape* state, double sampleRate);
void yy_tape_reset (YyJilesAthertonTape* state);
void yy_tape_set_solver (YyJilesAthertonTape* state, bool rk4);
// Carries the magnetisation only (a quality-path takeover).
void yy_tape_copy_state (YyJilesAthertonTape* dst, const YyJilesAthertonTape* src);
// In place: samples[i] = process(samples[i], amount). Any null pointer makes the call a no-op.
void yy_tape_process_block (YyJilesAthertonTape* state, float* samples, size_t n, float amount);

// Port of yinyeng::YangCompressor (Source/DSP/YangCompressor.*). Same fields, same defaults after init.
typedef struct YyYangCompressor
{
    double detectorCoefficient;
    double attackCoefficient;
    double fastReleaseCoefficient;
    double slowChargeCoefficient;
    double slowReleaseCoefficient;
    double meanSquare;
    double fastReduction;
    double slowReduction;
} YyYangCompressor;

void yy_yang_compressor_init (YyYangCompressor* state);
void yy_yang_compressor_prepare (YyYangCompressor* state, double sampleRate);
void yy_yang_compressor_reset (YyYangCompressor* state);
void yy_yang_compressor_copy_state (YyYangCompressor* dst, const YyYangCompressor* src);
// gains[i] = nextGain(detectorInput[i]). The buffers may be the same. Any null pointer makes the call a no-op.
void yy_yang_compressor_process_block (YyYangCompressor* state, const float* detectorInput, float* gains, size_t n);
// Returns 1 for a null state.
float yy_yang_compressor_current_gain (const YyYangCompressor* state);
float yy_yang_compressor_static_gain (float sinePeak);

#ifdef __cplusplus
}
#endif
