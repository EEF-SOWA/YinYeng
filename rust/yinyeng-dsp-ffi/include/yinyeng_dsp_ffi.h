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

#ifdef __cplusplus
}
#endif
