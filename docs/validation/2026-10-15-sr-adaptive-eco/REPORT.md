# SR-Adaptive Oversampling + Eco Taps — Validation (2026-10-15)

Scope: PR #9 (eon-platform v0.1.6 pin, per-host-rate stage adaptation,
eco 51-tap stage-0) plus the abandoned "Live" zero-latency tier.

## Changes

- QualityPath::prepare drops one oversampling stage per host-rate
  doubling above 48 kHz (round(log2(SR/48k)), clamped >= 1 for
  oversampled tiers). 96 kHz: 2x/2x/4x. 192 kHz: all 2x. The DSP sees
  roughly its 48 kHz internal rate at every host rate.
- eon-platform af0ec22 (v0.1.6): HbTaps51 eco stage-0 set, -53 dB ripple
  at 13 MACs/sample vs -65 dB at 18. ecoStage0 flag wired through up and
  both down paths (the stages==1 fast path initially bypassed it — caught
  by the new roundtrip test, real +5-sample delay defect).
- 48 kHz renders for Normal/High are bit-identical to PR #6 state.

## Objective measurements (YinYengQualityRender, integer-cycle DFT)

Alias floor, 20.5 kHz sine at yin=1/yang=1 amp 0.5 (worst spur < 18 kHz,
>100 Hz, DC excluded):

| SR | Eco | Normal | High |
|----|-----|--------|------|
| 48k | -89.4 dB | -95.5 dB | -94.2 dB |
| 96k | -95.9 dB | -95.9 dB | -94.3 dB |

THD @1 kHz, yin .7 yang .5 amp .4, High: -35.9 to -36.3 dB across
44.1-192 kHz (+-0.4 dB) — voicing is sample-rate invariant.

Level neutrality, yin=yang=0, 1 kHz: H1 ratio 0.995-1.001 all tiers.
DC residue at full drive: ~-70 dBFS. PDC: 51/47/35 samples at
48/96/192 kHz, equal across tiers per rate.

## Rejected: "Live" zero-latency tier

Implemented then reverted before commit. The processor pads every
quality path to the maximum tier latency for artifact-free switching
(compensationSamples = max - own), so a zero-internal-latency path still
reports 51 samples to the host — same PDC, strictly worse aliasing.
Changing that contract needs per-mode PDC re-reporting, which breaks
gapless quality switching and is not worth 1 ms.

## Gates

- eon-platform ctest 2/2; plugin ctest 10/11 (pre-existing &-path VST3
  manifest skip); AQG core all-pass; CI mac+windows green on PR #9.
- Remaining human gates: A/B listening, Ableton host load, LINK UI.
