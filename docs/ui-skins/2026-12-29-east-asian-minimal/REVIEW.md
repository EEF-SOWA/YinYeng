# YinYeng East-Asian minimal redesign — review

- Date: 2026-12-29
- Direction: East-Asian restrained minimal dark mastering instrument anchored by Sumi-ink (YIN) vs warm porcelain (YANG) macro dial materiality, a central column stacking a formula-driven harmonic waveform/spectrum preview above an adjacent IN/OUT level bridge, and a proportion-locked bottom console strip.
- Snapshots reviewed (all from `build-v018/YinYengUIShot build-v018/uishots-new`):
  `yinyeng-ui-min.png`, `yinyeng-ui-default.png`, `yinyeng-ui-max.png`, `yinyeng-ui-150pct.png`, `yinyeng-ui-preset.png`, `yinyeng-ui-bypass.png`.
- Saved artefacts: [before.png](before.png) (previous `docs/yinyeng-ui.png`, sha256 `1b75c0c6…`), [after.png](after.png) (new `preset` shot), [diff.png](diff.png) (from `tools/golden_compare.py`).
- Compare: `before` vs `after` differing 63.675 %, worst_delta 244 (exit 1 expected — a deliberate redesign).

## Rubric (design-quality-rubric.md, 6 items)

Scored on the 100 % (`default`) snapshot plus the 150 % and max/min renders for clipping checks.

| Item | Score | Reason | Next fix |
| --- | --- | --- | --- |
| Hierarchy | 5 | YIN (sumi) and YANG (porcelain) macros carry labels `YIN 陰` / `YANG 陽`, a large calibrated dial with celadon/gilt value arcs, the centre harmonic preview and the adjacent IN/OUT bridge read as one instrument; header controls and the bottom strip recede. | None. |
| Legibility | 4 | All labels ≥ 10.5 px Barlow, captions 11 px warm muted on ink (≥ 6:1); values 18 px. Full balance text `YIN +54 %` / `BYPASSED` fits at 820 with the emblem flush left and LINK flush right. Shared dB scale shows `+12`, `0`, `-12`, `-36`, `-60` at short heights; `0` sits on a background pill so the gilt line never strikes through it. | Meter width is 16 px; readable at 150 %. |
| Consistency | 4 | 4 / 8 / 12 / 16 / 24 / 32 px grid, `radiusSmall 4` / `radiusMedium 6`, five type steps, one 45° top-left light on caps, bevels and panels; single palette in `Palette.{h,cpp}` with no literals in drawing code. | None blocking. |
| Material and detail | 5 | Matte sumi ceramic cap with celadon recessed pointer and celadon value arc/halo/lit ticks; warm kiln porcelain cap with sumi-ink pointer and gilt value arc/halo/lit ticks; identical machined bezel geometry, recessed wells, 1 px gilt rules with diamond breaks, single vermilion seal. | None. |
| State feedback | 4 | Default, hover (controlHover), keyboard focus outlines, linked YANG dimmed and value box dimmed, BYPASSED dims stage dials + titles + preview waveform/bars + both `%` boxes immediately (no timer tick needed), AUTO GAIN off dims MATCH readout to 45 % and brightens immediately on click, PUNISH/BYPASS/LINK active keycaps, OUTPUT > 0 dB tape cue lights the gilt track segment and the strip caption becomes `OUT · TAPE`, OUTPUT ≤ 0 dB keeps only the subtle 0.28-alpha tape region (no stray end tick). | Hover on the custom header combo box is subtle. |
| Identity | 4 | Distinct East-Asian minimal identity: sumi-vs-porcelain material duality, Taiji emblem, 陰陽 vermilion seal in bundled Shippori Mincho (glyphs 陰/陽 only), gilt architectural rules. No trigrams, brush strokes or skin switcher. | None blocking. |

Average: 4.33 / 5.0 (all items ≥ 3).

## Polish pass (final, covers the 7 review findings)

1. Macro titles painted in `EditorDrawing::paintMacroTitles()`: `YIN` (Barlow SemiBold `textBody`, celadon) + `陰` (Mincho `textBody + 1`, 85 % alpha) centred over the left dial, `YANG` + `陽` in gilt over the right, both dimmed to 55 % under BYPASS.
2. Macro side computed from column width and stage height (`availW`/`availH`, clamped 164..248; 206 px at 820×560, 248 px at 980×640 and 1180×760, each `>= size.x / 5`); `drawRotarySlider` uses the bounds JUCE already passes (text box excluded) so there is no ~40 px gap, and the active arc, halo and lit ticks use `palette.yin` / `palette.yang`.
3. Balance row left/right sliced: 28 px emblem flush with `previewWell.getX()`, LINK flush right with `jlimit(76, 92, columnWidth / 3)`, value area ≈ 140 px at 820; `balanceText()` restores `" %"` and the `"BYPASSED" → "BYPASS"` workaround was removed.
4. Shared dB scale uses explicit label lists (`{ 12, 0, -12, -36, -60 }` under 150 px, `{ 12, 0, -12, -24, -36, -48, -60 }` at ≥ 150 px), `+12` formatted with a plus, 0 drawn over a background pill after the continuous gilt 0 dBFS line.
5. `configureValueFormatting()` is followed by `refreshMacroState()` + `refreshMatchReadout()` so recreated value Labels dim immediately; `autoGain.onClick` refreshes MATCH without waiting for the timer.
6. OUTPUT ≤ 0 dB draws only the subtle `palette.yang.withAlpha(0.28f)` tape region from 12 o'clock to max (end tick removed); above 0 dB the arc lights vivid gilt and the strip caption switches to `OUT · TAPE` in `palette.yang`, repainting the OUTPUT trim region when the threshold is crossed.
7. `HarmonicPreview` uses the pure odd `x^3`/`x^5` shape with `tanh(x * (1 + 1.2·yin))`, maps H2..H7 over `[-48, -10]` dB, keeps strict parity by transforming odd and even parts separately, and tints the wet trace celadon (YIN lean), gilt (YANG lean) or hanji text (balanced), muted when bypassed.

A short height margin (`space16 * 4`) was kept inside the height cap so the 820×560 dial does not collide with its title.

## Verified

- `cmake --build build-v018 --parallel`: exit 0, 0 warnings in changed UI/test sources.
- `ctest --test-dir build-v018 --output-on-failure`: all tests pass.
- `build-v018/YinYengEditorContractTests`: `PASS: editor contract`.
- `tools/ui-golden.sh build-v018`: 6/6 PASS, worst_delta=0 (goldens refreshed from the final build).
- `git diff --check`: exit 0.
- VST3: `pluginval --strictness-level 10 --validate build-v018/YinYeng_artefacts/Release/VST3/YinYeng.vst3` and `roadtest` on the same bundle (see final report for exit codes).

## Not verified

- Installed AU bundle under `~/Library/Audio/Plug-Ins/` (untouched; SHA256 preserved).
- DAW live screen, interactive hover/focus/keyboard behaviour on a real display, host automation of the preview outside the contract tests.
- Listening / audio measurements (DSP sources, processor, presets and parameter IDs untouched).
