---
name: juce-spatial-dsp
description: Use when building or reviewing reverb, convolution, true-stereo, binaural/HRTF, or ambisonic processing in JUCE, where channel matrices, impulse-response handling, and latency reporting become product requirements.
---

# JUCE Spatial DSP

Spatial processors differ from per-sample effects (compressors, saturators, wavetables) in a way that
breaks habits carried over from them. A saturator is one channel-independent nonlinearity. A spatial
processor is a **channel matrix with memory**, whose latency and tail are part of its host contract.

Separate five layers so that stereo, binaural, and ambisonic outputs can share one scene model:

```text
direct sound -> directional early reflections -> diffuse late reverb -> renderer -> host lifecycle
```

Keep field generation separate from output format. Collapsing them forces a rewrite when a second
output format is added.

## True stereo is not a JUCE checkbox

`juce::dsp::Convolution` with `Stereo::yes` applies the same path per channel. That is dual-mono.
True stereo needs four independent convolutions:

```text
yL = xL * h(L,L) + xR * h(L,R)
yR = xL * h(R,L) + xR * h(R,R)
```

Expose dual-mono, 2-channel IR, and 2x2 true stereo as **distinct, named modes**. Multichannel SRIR
generalises this to an `Mout x Min` matrix; budget memory and CPU accordingly.

## Latency and tail are product requirements

- `Convolution::getLatency()` is engine latency, not the IR's acoustic predelay or group delay.
- Report real algorithmic latency through `setLatencySamples()`; bypass must match it.
- An FDN's theoretical tail is infinite. Define a finite `getTailLengthSeconds()` from a decay
  threshold or a product cap.
- Changing latency during playback triggers a host restart path (VST3 `kLatencyChanged`). Prefer a
  fixed maximum over a dynamic value.
- Block size varies per call. Never cache it as a constant.

## IR and HRTF loading is a background job

Decode, resample, normalise, and partition **off** the audio thread, then publish the prepared engine
by ownership transfer. JUCE's own ConvolutionDemo shows this shape.

Specify the IR policy explicitly, because defaults silently change the sound:

- normalisation: peak, energy, or none
- leading silence: acoustic predelay or trimmed
- source sample rate and channel-count metadata handling
- fallback for malformed IRs, missing channels, or excessive length
- on switch: keep, fade, or drop the existing tail

Switching sequence: run old and new engines in parallel, align latency, crossfade, then resolve the
old tail. Equal-power crossfade is not automatically correct — highly correlated IRs produce a level
bump. Verify at arbitrary block offsets and under rapid re-switching.

## FDN stability is a design constraint

Use a lossless/unitary feedback matrix that stays stable for arbitrary delay lengths, and put damping
in a **separate** frequency-dependent filter rather than in the matrix. Guard DC, very low
frequencies, denormals, and freeze mode.

Do not hardcode a universal early/late split time; it follows from scene size and echo density.

## Binaural and ambisonic conventions

Fix conventions before writing code; mixing them is the most common defect.

- SOFA/AES69: convert coordinate axes, handedness, angle units, and distance units explicitly between
  the file and the internal scene.
- Interpolate direction continuously for moving broadband sources; nearest-neighbour switching
  audibly clicks. Verify ITD, ILD, spectral notches, and total energy stay continuous.
- HRTF generation and loading are not realtime-safe.
- Ambisonics: pick ACN/SN3D and never implicitly mix with FuMa. 3D order N has `(N+1)^2` channels, so
  rotation, decoding, and HRTF convolution costs grow fast.
- Map buses by semantic speaker type, not channel index, and define a deterministic fallback for
  unsupported layouts.

`AudioChannelSet::ambisonic` exists, but the orders and layouts a host will actually accept must
still be negotiated in `isBusesLayoutSupported`.

## Geometry updates

Compute raycasts, occlusion, and distance on an update thread and hand an immutable snapshot to the
audio thread. Order the direct path as:

```text
distance gain -> air absorption -> directivity -> occlusion/transmission -> propagation delay/Doppler
```

Doppler needs a consistent unit system and a fractional resampler whose phase state stays continuous.
Smooth or clamp velocity changes or you get zipper noise and pitch clicks.

## Verification

Beyond the usual build/test gates, spatial work needs:

- **Matrix accuracy.** Feed an impulse into each input channel separately and compare every
  `h(out,in)` against a golden IR. Null-test against an offline FFT reference.
- **Decay.** Per-octave EDT and T20/T30/RT60 against the target curve.
- **Stability.** Long silent tails, freeze, and extreme parameters produce no divergence, DC, or NaN.
- **Echo density.** Track normalised echo density over time; confirm the late field reaches
  Gaussian-like mixing.
- **Decorrelation.** Low coherence alone is not a pass. Also check mono fold-down comb filtering,
  timbre shift, and transient smear.
- **Binaural.** Azimuth/elevation sweeps with continuous ITD/ILD/spectrum, and no click on HRTF switch.
- **Ambisonic.** Per-ACN basis impulses and an encode -> rotate -> inverse-rotate round trip.
- **Switching.** Rapid IR/HRTF changes at arbitrary block offsets: no discontinuity, overshoot,
  latency drift, or CPU spike.
- **Realtime.** Zero allocations and locks after prepare, across 32-1024 sample blocks and
  44.1-192 kHz, with p95/p99 CPU and deadline misses recorded.

Set numeric thresholds per product; they do not follow automatically from any standard. Treat these as
absolute: zero callback allocations/locks, zero NaN/Inf, sample-accurate latency and matrix paths.
