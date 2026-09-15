# YinYeng Wave 2 — Thermal Operating-Point Drift (2026-09-16)

Base: main @ c294f9e (Wave 1 alias reduction). Listening gates remain
skipped per user policy ("skip listen, show result text").

## Literature source

User-supplied PDF: "From Algorithm Analysis to AI Integration: A Blueprint
for Building High-Fidelity Analog Emulation Plugins" (Downloads, saved
2026-08-05). Key claims adopted this wave:

- UAD-class emulation reproduces "component tolerances, temperature drift,
  and other real-world imperfections" (section: UAD strategy).
- Aggressive oversampling + steep antialiasing filtering is the UAD
  aliasing countermeasure -> already implemented in Wave 1
  (polyphase IIR halfband + ADAA-1) and NORMAL=4x/HIGH=8x oversampling.
- Minimum 4x oversampling recommended for saturation plugins.
  ECO=2x remains intentionally lighter.

## Change

Deterministic common-mode thermal drift of the YANG operating point
(Source/DSP/HarmonicEngine.{h,cpp}): two incommensurate slow sinusoids
(7.3 s and 19.1 s periods, depth 3.5% + 2.0%) scale the glide-smoothed
valve bias target. No RNG: renders stay bit-identical. Common-mode by
design — one hardware unit shares thermal state across channels; the
per-channel difference remains owned by the existing component-tolerance
detune (1.045 right channel). Digital silence is unaffected (tanh(0) = 0
regardless of drive scaling).

## Gate results (build /private/tmp/yinyeng-qcheck-build)

| Gate | Result |
|---|---|
| DSPTests (incl. new determinism + silence-safety test) | pass (exit 0) |
| PluginTests (9 checks incl. stereo spread contract) | pass (exit 0) |
| ctest full suite | 9/9 passed |
| AQG core suite | PASSED (/private/tmp/yinyeng-aqg-wave2-20260916/report.md) |
| pluginval strictness 10, 44.1/48/96 kHz, blocks 64-1024, seed 91620263 | SUCCESS (exit 0) |

New regression: identical double-render must be bit-identical (drift uses
a monotonic sample counter, reset() zeroes it), and silence output must
stay within the established 1e-7 tolerance.

## Installation

- Installed: ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3
  binary sha256 7826b1a2bbd8a63b4ab87173cf2c883f57bfdd44eea9abeb143cfe71b7ea4df0
- Previous build moved to ~/.Trash/YinYeng.vst.prev-wave2-20260916-031659

## Not proven by this report

- Human listening: skipped at explicit user request.
- Host load (REAPER / Ableton Live) of this exact build: not re-run.
- Audible benefit of 0-5.5% slow bias wander: unmeasured; claim is
  mechanism fidelity, not perceived improvement.
