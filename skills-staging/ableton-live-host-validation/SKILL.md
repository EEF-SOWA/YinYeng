---
name: ableton-live-host-validation
description: Use when validating a VST3 or AU plugin inside Ableton Live on macOS, including scan failures, parameter exposure, sidechain routing, latency compensation, freeze and export differences, or session recall.
---

# Ableton Live Host Validation

Live acceptance is a separate evidence layer from `pluginval` and `auval`. Those check API and format
conformance; they do not check Live's scan, device panel, routing, delay compensation, or export.

Ship **Universal 2 VST3 as primary and AUv2 as an equal regression target** on macOS. Add AUv3 only
when a product requirement calls for it.

## Live-specific traps

**Scanning is asynchronous.** A plugin missing from the browser for a moment is not yet a failure, and
a name in the cache is not proof it loads. If a normal rescan does not fix it, Option-click Rescan for
a deep scan. Multiple Live instances can interfere with indexing.

Keep the scan folders clean. Archives, `_tmp` bundles, and stale copies alongside real bundles cause
duplicate and phantom entries.

**Parameters have a 64 boundary.** At 64 or fewer, Live exposes them automatically. Above that, the
user picks them via Configure, and that choice is stored per instance in the Set. Adding, removing, or
reordering parameters is therefore a regression risk. Spatial plugins cross 64 easily.

**Parameter IDs are permanent.** Never change or reuse a VST3 `ParamID`; keep JUCE `ParameterID`
stable and increase `versionHint` monotonically. Do not swap AU and VST3 instances of the same
product inside one Set.

**Do not judge latency by eye.** Live's graphics are not delay-compensated. Measure with an impulse
render and sample indices.

**Reduced Latency When Monitoring does not remove plugin latency.** It reduces the compensation Live
adds on monitored tracks, so return and dry paths can drift apart, and automation recorded on an armed
track with a latency plugin can land at a different position.

**Export is not realtime.** Render Start/Length bounds the output, so a tail shorter than the render
window gets cut. Render as Loop is two-pass and folds the first pass's tail into the loop start.
Session freeze uses limited loop cycles, so long feedback or free-running envelopes can differ from
realtime.

**A plugin crash takes Live down.** There is no per-plugin isolation. Option-launch is recovery, not
a quality gate.

**Sidechain requires a real aux input bus.** Live's sidechain panel appears only if the plugin exposes
one. If the GUI also has a sidechain toggle, keep both states synchronised.

## Smoke set (every build)

1. Clean install, found in browser, inserts
2. Silence / sine / impulse pass through with no NaN or blowup
3. Editor opens, closes, resizes
4. Parameters sync both ways between GUI and Live's device panel
5. Save and reopen the Set; values match
6. Reported latency equals impulse-measured latency
7. 20 instantiate/delete cycles with no crash

## Regression matrix (release candidates)

Axes: format (VST3/AUv2) x CPU (arm64 native / Rosetta x86_64) x sample rate (44.1/48/96 kHz) x
buffer (32/128/1024) x layout (mono/stereo main, sidechain absent/mono/stereo) x processing
(realtime, offline export, Render as Loop, Freeze/Bounce) x PDC (Delay Compensation and RLWM on/off).

Cover at minimum:

- Scan after update, reinstall, and deep rescan: no duplicate or phantom entries
- Parameter ID inventory diff against the previous release; 64/65+ Configure behaviour
- Automation in both Arrangement and Session, including ramps and steps
- State migration from Sets saved by the previous two versions
- Sidechain source switching during playback, and silence clearing
- MIDI/MPE: dense same-block events, same-sample note on/off, overlapping same pitch
- Transport: seek, scrub, loop boundary, tempo ramp, time-signature change
- Latency across arm/monitor, return, group, and main paths, plus bypass
- Realtime vs offline export determinism, with a render window longer than the tail
- `Log.txt` and macOS crash reports contain no frames from the product

## Architecture check

Run `scripts/check_universal.sh <bundle>` to confirm the host binary and every bundled dylib carry
both `arm64` and `x86_64`. A universal host binary with a single-arch dependency still fails to load.

## Reporting

Record three layers separately and never merge them:

1. `auval` / Steinberg Validator — API and format
2. Automated DSP, state, and automation tests — product logic
3. Actual Live load, UI, routing, PDC, export, Set reopen — host acceptance
