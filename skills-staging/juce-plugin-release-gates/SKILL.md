---
name: juce-plugin-release-gates
description: Use when reporting that a JUCE audio plugin builds, passes, is installed, or is ready to ship, and when deciding what still needs verification before release.
---

# JUCE Plugin Release Gates

A JUCE plugin has five independent evidence layers. Passing one says nothing about the others.
Report each layer separately and never let a lower layer imply a higher one.

## The five gates

| Gate | Produces | Does NOT prove |
|---|---|---|
| G1 Build | compiled bundle, arch slices | that DSP is correct |
| G2 Offline | unit/CTest results, rendered WAV, numeric measurements | that a host can load it |
| G3 Format | `pluginval`, `auval`, VST3 Validator | that the DAW accepts it, or that it sounds right |
| G4 Host | real DAW load, UI, routing, PDC, export, session recall | that it sounds right |
| G5 Audition | listening evidence | anything reproducible |

**Never write a claim that spans gates without evidence for each one.**
"빌드 성공" is G1 only. "pluginval SUCCESS" is G3 only. Neither is "작동한다".

## Wording rules

State the gate you actually ran, with its command and result:

- G1 `cmake --build Build --config Release` → 빌드 성공. DAW 로드는 미검증.
- G2 `ctest --test-dir Build --output-on-failure` → N/N 통과.
- G3 `pluginval --strictness-level 5` → SUCCESS. 호스트 로드는 별개.
- G4 실제 DAW에서 로드/재생/export 확인.
- G5 청감 확인.

Forbidden without matching evidence: "완료", "작동함", "정상", "문제 없음", "검증됨".
If a gate was not run, say `미검증` and name the command that would run it.

## Gate details

### G1 Build

On macOS also verify architecture slices, or Apple Silicon hosts will reject the bundle:

```bash
lipo -archs "Build/<Target>_artefacts/Release/VST3/<Name>.vst3/Contents/MacOS/<Name>"
# expect: x86_64 arm64
```

Check bundled dylibs/frameworks too. A universal host binary with a single-arch dependency still fails.

A stale or reused build directory is a common source of false results. When the cache or generated
rules are suspect, configure into a fresh directory rather than reusing one. Verify the exact target
you intend to ship, not a neighbouring worktree or branch.

### G2 Offline

Register headless checks with CTest so they run without a host. Useful shapes, all already proven
in this workspace:

- **Numeric DSP measurement.** Goertzel-based THD, timing, and mix tests that compile against the
  DSP header alone, with no plugin framework. These catch DSP regressions in seconds.
- **Source-level realtime contract.** A CMake script that greps the processor source for forbidden
  calls (locking entry points) and required lock-free ones, failing the build if violated.
- **Offline WAV render.** A small target that renders audio to a file so behaviour can be inspected
  without a DAW.
- **State/preset smoke.** Save, reload, and compare parameter state.

A rendered WAV is G2 evidence of processing. It is not G4 evidence of host behaviour and not G5
evidence of how it sounds in a mix.

### G3 Format validators

Run these, and record the strictness level and the exact binary path tested:

```bash
pluginval --strictness-level 5 --validate <path>.vst3
auval -v aufx <SUBT> <MANU>
```

Validate the **installed** bundle as well as the build-tree one. They can differ.

What they do not check: DSP quality, custom UI behaviour, DAW-specific routing and automation.
Apple states plainly that `auval` does not exercise custom views or event APIs.

### G4 Host

Requires a real DAW. Cannot be inferred from G1-G3. See the Ableton-specific skill when the target
host is Live.

### G5 Audition

Subjective. Keep it separate and never merge it into a pass/fail table.

## Absolute gates

Regardless of layer, these must hold:

- No allocation, lock, file I/O, or UI work in the audio callback after `prepareToPlay`
- No NaN/Inf in any output
- Reported latency matches measured latency
- Parameter IDs never change or get reused across versions

## Installed-artifact hygiene

Plugin scan folders must contain only real bundles. Archives, `_tmp` bundles, and leftover copies
in `~/Library/Audio/Plug-Ins/VST3` or `Components` cause duplicate and phantom entries during host
scans. Inspect before blaming the plugin, and move rather than delete when clearing them.

## Red flags

- Reporting "완료" after only a build
- Treating `pluginval SUCCESS` as DAW compatibility
- Treating an offline WAV as proof of latency or host behaviour
- Claiming an install without confirming the destination bundle
- Reusing a build directory after CMake edits, then trusting the result
