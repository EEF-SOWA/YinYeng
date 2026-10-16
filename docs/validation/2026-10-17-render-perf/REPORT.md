# 2026-10-17 harmonic render perf: bit-identity and cost

Scope: commit 1472593 (ADAA antiderivative caching, templated antialias
paths, shared thermal drift, compEff pow skip, eon-platform
v0.1.6-yinyeng1 mirrored HalfBand2x) plus the follow-up that stops the mono
path from supplying drift to the idle engine. Reference build: 734d937.

Build: Release, Universal 2, YINYENG_BUILD_PLUGIN=ON, Apple clang 16.0.0,
JUCE from /Users/sungha/JUCE. eon-platform 562ce67 (v0.1.6-yinyeng1,
PR eefsowa-source/eon-platform#1 to merge it into main).

## Bit-identity

| check | result |
|---|---|
| `evidence/diff.cpp` Processor: 48/96/176.4/192 kHz, 700 random-size blocks, yin/yang zero crossings, antialias toggles, bypass, mono, mid-run reset, NaN input, tolerance 1.045 | identical, arm64 `61461f52…cbee`, x86_64 `9895e81a…e1b0` |
| same harness, HarmonicEngine direct with ADAA2/antialias toggles (finite input) | identical, `c1bfef6f…8d06` |
| `evidence/pr.sh` plugin renderer: 44.1-192 kHz × Eco/Normal/High × two_tone/sine/silence/nonfinite, block pattern 64,127,256,1,513 | 48/48 identical |
| plugin renderer vocal/drumbus over the same grid | 24/24 identical |
| yin/yang macro gates (0/1, 1/0, 0/0) on drumbus, High | identical |
| `evidence/os.cpp` eon Oversampler v0.1.6 vs v0.1.6-yinyeng1, stages 1-3 × eco | identical arm64/x86_64; ASan/UBSan + libc++ debug hardening clean |

The mono drift follow-up re-ran every row above against the stored 734d937
outputs with the same result.

## Cost

`YinYengQualityRender --fixture vocal --sample-rate 48000
--duration-samples 4800000 --block-pattern 512 --yin 0.7 --yang 0.5
--quality 2`, arm64, three alternating runs:

| build | s |
|---|---|
| 734d937 | 22.12 / 22.74 / 22.24 |
| 1472593 | 18.83 / 18.85 / 18.32 |

Mean 22.37 s to 18.67 s (-16.5%); outputs byte-identical.

## Gates

- CTest 11/11 pass (plugin-on build).
- pluginval 1.0.4 strictness 10, in-process, GUI tests skipped: SUCCESS on
  the built VST3, SHA-256
  `cb1f9cb9d2138dec99fb503e10664629cc461922f9c599bcab8d48265a33db26`
  (44.1/48/96 kHz, blocks 64-1024). Ad-hoc signed.

Not performed: auval (needs installation), DAW host load, listening,
Developer ID signing, notarization. The installed bundles in
~/Library/Audio/Plug-Ins are not this build.

## Final-binary recheck (a59e896 + README note)

Release build configured through a `&`-free symlink path
(`ln -s <repo> /tmp/yinyeng-src`, `cmake -B /tmp/yinyeng-rel`), because the
VST3 manifest step mis-quotes the `&` in the checkout path. Same compiler,
flags and eon-platform pin (v0.1.6-yinyeng2, 4-lane half-band FIR).

- Bit-identity: the same 4 SR x 3 quality x 6 fixture grid plus the three
  yin/yang macro gates re-rendered with the final YinYengQualityRender:
  75/75 outputs byte-identical to the stored 734d937 references.
- ctest 11/11 in the clean-path build, YinYengVST3Manifest included.
- pluginval 1.0.4 strictness 10 (in-process, GUI skipped): SUCCESS on the
  release VST3, MacOS binary SHA-256
  `c5e37605ec1fa60af7132886fba877febc1486a45faceb85d0ffd435b5edd846`.
- auval: PASS after installing the release AU to ~/Library/Audio/Plug-Ins,
  MacOS binary SHA-256
  `f4ebd0bc91efa5b2ac2c37dc3f22067051787a08348a6e0c71f186a528b9d1ac`.

Still open: DAW host load, listening, Developer ID signing, notarization,
and pushing the YinYeng commits (main is ahead of origin).

