# Fresh gate after wave 1-4 + review fixes - 2026-09-19 (KST)

## What was verified

Gate rerun on main at `6ead926` (wave 4 analog finish + review fixes:
flux integrator, triode ADAA edge, engine ownership) plus the harness
fix committed as `d797c40`.

### Build (fresh configure, no cached state)

- Configure: repo symlink `/private/tmp/yinyeng-src` -> `-B`
  `/private/tmp/yinyeng-fresh-gate` (ampersand-free, per TEST_REPORT.md
  VST3 post-processing constraint), Ninja, `CMAKE_BUILD_TYPE=Release`,
  `YINYENG_BUILD_PLUGIN=ON`, `YINYENG_BUILD_TESTS=ON`.
- JUCE: local `/Users/sungha/JUCE` (9.0.2). NOTE: previous evidence used
  JUCE 8.0.14; this is the first gate on JUCE 9.0.2.
- Build: exit 0.

### Tests

- CTest: **9/9 pass** (QualityFixture, DSP, LevelMatcher, FactoryPreset,
  PresetRender, Plugin, EditorContract, UIShot, VST3Manifest). Fixture
  test exercised the plugin-linked renderer path including the `--input`
  render and Eco/High hash comparison.
- Python quality suite (`quality/tests`, unittest): **53/53 OK**.
- DSP-only config (repo `build/`, `YINYENG_BUILD_PLUGIN=OFF`): 5/5 pass
  after the harness fix (was 4/5 with a structural failure).

### Binary identity

- VST3 executable:
  `/private/tmp/yinyeng-fresh-gate/YinYeng_artefacts/Release/VST3/YinYeng.vst3/Contents/MacOS/YinYeng`
- SHA-256:
  `226ad2396c323fa26126ec344cdead7b9574810f074130274f16aac64993a7e8`
- NOT installed; installed reference
  (`~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3`, SHA-256 `5df7fd98...`,
  built 2026-09-17) intentionally untouched.

## Blocked / not verified in this run

- **pluginval strictness 10**: could not be reproduced. pluginval 1.0.4
  (homebrew Caskroom) stalled at 0% CPU with no output before the first
  test phase when launched both from this session and via the user GUI
  session (osascript). Processes were stopped without results. The
  2026-09-15/16 pluginval SUCCESS records therefore remain the latest
  pluginval evidence and predate the wave 1-4 DSP commits.
- **DAW host validation** (REAPER/Ableton), real-time CPU/dropout,
  save/reopen, and human listening: not attempted this run; all remain
  separate pending gates.
