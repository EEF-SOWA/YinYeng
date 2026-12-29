# YinYeng GUI refactor roadmap and agent handoff

**Status — all five phases complete.** No GUI refactor phase remains. Remaining gaps are AU validation, DAW project reopen and listening (see below).

## Roadmap

| Phase | Status | Change | Acceptance criteria |
| --- | --- | --- | --- |
| 1. Initialization | Done in `c3e9ab4` | Split the constructor into six private methods. | Initialization order preserved, editor tests and nine snapshots passed. |
| 2. Layout | Done in `4dcc9ab` | Extract `EditorLayout` under `Source/UI/`. | Controls, captions, painting and repaint bounds share geometry. All supported window shapes retain their layout. |
| 3. Drawing | Done in `e42cd7b` | Move editor painting into `EditorDrawing` using Phase 2 geometry and existing drawing helpers. | Preserve layer order, all four skins, macro-driven artwork, BYPASSED text and 150% rendering. |
| 4. Presets | Done in `fe3f368` | Isolate browser selection, save and host synchronization in `PresetBrowser`. | Fresh state shows no selection. User recall survives timer ticks. Same-index factory recall takes ownership. Save and overwrite callbacks remain safe after editor closure. |
| 5. Refresh | Done in `8d097de` | Consolidate duplicate readout colours and remove redundant repaints only where tests demonstrate equivalent coverage. | Keep meters at 30 Hz, peak text at 6 Hz, immediate linked YANG movement, macro fades and silence behaviour. |

Follow-up cleanup `e388a7a` removed the `captionFontFor` forwarder, hoisted repeated gwae geometry and moved editor bounds into `EditorLayout`.

Keep DSP, parameter and component IDs, plugin identities, state keys, fonts, assets and golden images unchanged. Preserve keyboard focus, accessibility and the editor-only skin preference. Keep JUCE components and APVTS attachments owned by the editor during Phase 2.

## Phase 2 handoff

Start in `/Users/sungha/dev/YinYeng` on `dsp/upgrade`. Check `git status -sb` and `git log -3 --oneline` before editing. The last GUI code commit is `c3e9ab4`. Preserve subsequent work. Read `AGENTS.md`, the audio-plugin-craft skill, `ARCHITECTURE.md` and `README.md`.

1. Read [PluginEditor.cpp](../../Source/PluginEditor.cpp) from `resized()` through `layoutStrip()`, plus `gwaeCorners()`, `emblemRepaintArea()` and `paintBackdrop()`. Trace the corresponding fields in [PluginEditor.h](../../Source/PluginEditor.h) and [EditorTestAccess](../../Tests/EditorContractTests.cpp).
2. Calculate the header, stage, strip, captions and control rectangles from local bounds using [Tokens.h](../../Source/UI/Tokens.h). Preserve integer rounding, the shared toggle width and the centre column calculated from the full editor width. Keep `setBounds()` and slider text-box updates in the editor.
3. Make painting and invalidation consume the same layout. The taiji field extends above and below the stage. Retain the repaint margin and header stamp coverage, including the empty-layout guard. Keep the drawing order unchanged.
4. Register any new implementation file in `target_sources(YinYeng PRIVATE ...)` in [CMakeLists.txt](../../CMakeLists.txt). Adapt test accessors to read the new geometry. Keep expected values independent of the implementation.
5. Extend the minimum-size overlap check in `testNoVisibleControlsOverlap` to cover 820×760, 980×640, 1180×560 and 1180×760 alongside 820×560. Check these cases before moving geometry so any existing failure is distinguishable from a regression.

Leave Phase 1 sequencing intact. Attachments install formatters before `configureValueFormatting()` overrides them. Skin changes recreate macro text boxes, so retain `bindMacroTextBoxes()`. LINK changes the displayed YANG position while preserving the stored value.

## Verification and return

The local baseline uses CMake 4.4.5, Ninja, Release, `YINYENG_DSP_RUST=OFF` in `build-v018`. A fresh checkout can use the README Release configuration in `build` instead. Run the focused checks before edits and after extraction. Capture exit codes and logs.

```sh
b=build-v018
cmake --build "$b" --target YinYengEditorContractTests YinYengUIShot --parallel &&
ctest --test-dir "$b" -R 'YinYeng(EditorContractTests|UIShot)' --output-on-failure &&
uv run --no-project --offline tools/ui-golden.sh "$b"
```

Run the full suite once on the final code, then validate the built VST3 on this Mac.

```sh
cmake --build "$b" --parallel &&
ctest --test-dir "$b" --output-on-failure -j 4 &&
git diff --check

vst="$PWD/$b/YinYeng_artefacts/Release/VST3/YinYeng.vst3"
pluginval --strictness-level 10 --validate "$vst" &&
~/dev/audio/roadtest/build/roadtest_artefacts/Release/roadtest "$vst"
```

**Final evidence on `e388a7a`.** CTest passed 16/16. All nine golden comparisons reported `worst_delta=0`. VST3 pluginval level 10 and roadtest passed. The installed AU SHA256 differed from the build. Leave installed plugins untouched. AU validation, DAW project reopen and listening remain unverified.

If a check fails, report the failing case, expected and observed result, diff and log path. Keep the original thresholds and PNGs. Obtain an independent read-only review for the multi-file change. The user-facing agent commits only the verified phase on the current branch. Return the commit, changed files, checks, remaining gaps and next phase. Leave pushing to the user’s explicit request.
