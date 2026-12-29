# YinYeng East-Asian Minimal UI Redesign Plan

- **Date**: 2026-12-29
- **Repository**: `/Users/sungha/dev/YinYeng`
- **Base commit**: `bf0c591` on `main`
- **Build directory**: `build-v018` (pre-warmed Ninja Release, `YINYENG_DSP_RUST=OFF`, JUCE 8.0.17, `eon-platform` v0.1.8)
- **Tools**: `pluginval` at `/Users/sungha/.local/bin/pluginval`, `roadtest` at `/Users/sungha/dev/audio/roadtest/build/roadtest_artefacts/Release/roadtest`

## Required Reference Docs (Read Before Editing)

- `AGENTS.md`
- `ARCHITECTURE.md`
- `/Users/sungha/dev/audio/knowledge/plugin-rules.md`
- `/Users/sungha/dev/audio/knowledge/ui/design-quality-rubric.md`
- `Source/UI/Fonts/PROVENANCE.md`

---

## 1. Direction & References (Rubric Step 1)

- **One-sentence direction**: An East-Asian restrained minimal dark mastering instrument anchored by Sumi-ink (YIN) vs warm porcelain (YANG) macro dial materiality, a central column stacking a formula-driven harmonic waveform/spectrum preview above an adjacent IN/OUT level bridge, and a proportion-locked bottom console strip.
- **Three references**:
  1. `/Users/sungha/dev/eon-audio-plugins/docs/screenshots/silk.png` — clean parametric harmonic waveform visualization that communicates nonlinear coloration at a glance.
  2. Softube Weiss / Teenage Engineering — single 45-degree top-left directional light, calibrated ticks, strict 4 px spacing and token discipline.
  3. `docs/ui-skins/2026-11-07-oriental-meter/DESIGN.md` restraint philosophy — **ZERO** trigrams/gwae, **ZERO** brush strokes, **ZERO** multi-skin switcher; identity comes strictly from whitespace/margin discipline, 1 px gilt hairline rules, black-vs-white ceramic dial duality, and a single small vermilion seal.

---

## 2. Hard Invariants (Do Not Break)

- Do **NOT** touch:
  - `Source/DSP/*`
  - `Source/PluginProcessor.*`
  - `Source/ParameterIds.h`
  - `Source/Presets/*`
  - `Source/UI/PresetBrowser.*`
  - `Source/UI/Fonts/*`
  - `PLUGIN_CODE`, `PLUGIN_MANUFACTURER_CODE`, `BUNDLE_ID`, or APVTS parameter IDs / state keys.
- Pure JUCE vector rendering only; no external raster images, no WebView/Visage/foleys, no new fonts.
- **Bundled font glyph constraint** (`Source/UI/Fonts/PROVENANCE.md`):
  - `ShipporiMincho-SemiBold.ttf` is subsetted to printable ASCII (`U+0020-007E`) plus exactly 6 hanja: `陰` (`U+9670`), `陽` (`U+967D`), `奇` (`U+5947`), `偶` (`U+5076`), `逆` (`U+9006`), `鱗` (`U+9C57`).
  - **NEVER** draw any other hanja (such as `衡`) or Hangul with `wordmarkFont`, as it will fall back to an OS font and break cross-machine rendering.
  - Use `Barlow-Medium` / `Barlow-SemiBold` for all Latin labels, numbers, and controls.
  - Use `ShipporiMincho-SemiBold` **ONLY** for the header wordmark `"YIN & YENG"`, the single small vermilion seal (`陰`/`陽`), and subtle macro hanja accents (`陰` / `陽`).
- **Visible leaf component rule**: `EditorContractTests` counts every visible identified leaf `juce::Component`. Keep all decorative/painted layers — including `HarmonicPreview`, gilt rules, vermilion seal, shared meter scale, and captions — inside `EditorDrawing::paint()`, **NOT** as child `juce::Component` instances.
- Keep all 18 required component IDs:
  `yinMacro`, `yangMacro`, `input`, `mix`, `output`, `autoGain`, `quality`, `analogFinish`, `bypass`, `link`, `punish`, `presetBrowser`, `inputMeter`, `outputMeter`, `compensationReadout`, `inputReadout`, `outputReadout`, `deltaReadout`
  plus `savePreset`, keyboard focus order, tooltips, double-click resets, and resize limits `820x560`..`1180x760`.
- Do **NOT** touch installed plugin binaries under `~/Library/Audio/Plug-Ins/` (preserve existing AU SHA256).

---

## 3. Single Locked Palette (`Source/UI/Palette.h`, `Source/UI/Palette.cpp`)

WCAG contrast checks pre-verified `>= 5.0:1` against `background` (`#101211`) and `panel` (`#151817`) (and against ceramic caps for dial pointers):

| Token | Value | Role / Verified Contrast |
| --- | --- | --- |
| `background` | `0xff101211` | Warm sumi ink base |
| `backgroundTop` | `0xff151817` | 45-deg top-left subtle illumination |
| `surfaceWell` | `0xff0a0c0b` | Deep recessed wells: meters, harmonic preview, `MATCH` readout |
| `panel` | `0xff151817` | Bottom strip base |
| `panelTop` | `0xff1b1f1d` | Bottom strip top gradient |
| `control` | `0xff1c201e` | Control surface base |
| `controlTop` | `0xff252a27` | Control surface top gradient |
| `controlHover` | `0xff2b312d` | Control hover surface |
| `hairline` | `0x1eefe6d6` | Warm low-alpha border |
| `hairlineStrong` | `0x38efe6d6` | Strong warm border |
| `giltRule` | `0x48bfa575` | 1 px East-Asian hairline rule & 0 dBFS reference line |
| `shadow` | `0x8c000000` | Drop shadow / bezel recess |
| `text` | `0xffece6da` | Warm hanji off-white (`15.13:1` vs `background`) |
| `textMuted` | `0xff9e998c` | Secondary captions (`6.62:1` vs `background`, `6.29:1` vs `panel`, `5.86:1` vs `panelTop`) |
| `yin` | `0xff6fc4b0` | Restrained celadon/jade — YIN arc, label, odd harmonics H3/H5/H7 **ONLY** (`9.13:1` vs `background`, `8.68:1` vs `panel`) |
| `yang` | `0xffddb26b` | Warm gilt amber (`R > G > B`) — YANG arc, label, even harmonics H2/H4/H6, `OUTPUT > 0 dB` tape cue **ONLY** (`9.54:1` vs `background`, `9.07:1` vs `panel`) |
| `yinTrack` | `0xff1b2c28` | YIN inactive arc track |
| `yangTrack` | `0xff33291b` | YANG inactive arc track |
| `meterFill` | `0xffc9c3b5` | Neutral warm hanji gray for **BOTH** IN and OUT meters (`11.17:1` vs `surfaceWell`) — eliminates IN=YIN / OUT=YANG semantic collision |
| `meterTrack` | `0xff222624` | Neutral recessed meter bed |
| `activeNeutral` | `0xffe2d6be` | Neutral warm ivory accent for active utility toggles (`LINK`, `ANALOG`, `AUTO GAIN`) |
| `alert` | `0xffe35d47` | Vermilion — `PUNISH` active, meter `> 0 dBFS` clip, header `陰陽` seal **ONLY**, `<= 3%` screen area (`5.30:1` vs `background`, `5.04:1` vs `panel`) |
| `sumiCapTop` | `0xff262b29` | YIN matte black ceramic cap top (`yin` pointer: `6.99:1` vs `sumiCapTop`) |
| `sumiCapBottom` | `0xff151817` | YIN matte black ceramic cap bottom |
| `porcelainCapTop` | `0xffebe4d5` | YANG warm kiln porcelain cap top (`porcelainPointer`: `13.83:1` vs top) |
| `porcelainCapBottom` | `0xffcfc5b2` | YANG warm kiln porcelain cap bottom (`porcelainPointer`: `10.24:1` vs bottom) |
| `porcelainPointer` | `0xff1c1915` | Dark sumi-ink recessed pointer on YANG porcelain cap |

---

## 4. Typography & Spacing Tokens (`Source/UI/Tokens.h`)

- **Spacing grid**: `4 / 6 (labelGap only) / 8 / 12 / 16 / 24 / 32`
- **Radii**: `radiusSmall = 4.0f`, `radiusMedium = 6.0f`
- **Type scale** (5 steps max, all key text `>= 10.5 px`):
  - `textCaption = 11.0f`
  - `textLabel = 12.5f`
  - `textBody = 13.5f` (or `14.0f`)
  - `textValue = 18.0f` (macro `%` readout & balance headline)
  - `textWordmark = 22.0f` (header `YIN & YENG`)
- **Control sizing invariants**:
  - `macroMinSide = 164`, `macroMaxSide = 248` — ensures `yin->getWidth() >= size.x / 5` holds across `820 -> 164`, `980 -> 196`, `1180 -> 236`.
    - When `TextBoxBelow` (`macroReadoutHeight = 26`) is attached to `yinMacro` / `yangMacro`, keep both slider bounding boxes identical (`yin->getWidth() == yang->getWidth() && yin->getHeight() == yang->getHeight()`) and wide enough so `yin->getWidth() >= size.x / 5` while the dial circle stays well-proportioned above the always-visible `%` box (e.g., width `macroSide`, height `macroSide + macroReadoutHeight`, or square `macroSide x macroSide` with `TextBoxBelow` taking `24 px` at bottom).
  - Strip toggle width clamped: `toggleMinWidth = 92`, `toggleMaxWidth = 118`, `controlHeight = 32` (never stretches to 220 px at `1180` width).
  - Trim knob cell height/width gives a `>= 44 px` dial area + `18 px` readout below (`>= 32x32` click target).

---

## 5. Layout Architecture (`Source/UI/EditorLayout.h`, `Source/UI/EditorLayout.cpp`)

Must remain overlap-free and unclipped across **ALL five tested sizes**: `820x560`, `820x760`, `980x640`, `1180x560`, `1180x760` (and `150%` scale).

### Header (`headerHeight = 50`, outer margin `space24`)
- **Left**: crisp `22x22` monochrome geometric Taiji mark + `"YIN & YENG"` (`Shippori Mincho 22 px`) + small `18x20` vermilion seal (`陰`/`陽` stacked in Mincho, `alert` fill @ 85% alpha, warm ivory glyphs). Adjust `wordmarkWidth` cleanly (`~232 px`) so it never collides with `QUALITY` at `820 px`.
- **Right**: `QUALITY` (`108..116 px`), `PRESET` (`>= 120 px`), `SAVE` (`60 px`), `BYPASS` (`96..104 px`), all aligned on one row (`headerRowY`, height `32`).
- **Divider below header**: 1 px `giltRule` line with a deliberate whitespace break around `x = 68%..74%` (East-Asian architectural rule rhythm, no heavy double-box chrome).

### Stage (`stageArea`) — 3-column symmetric layout
- `centreColumnWidth = jlimit(236, 320, localBounds.getWidth() * 300 / 1000)`.
- **Left / Right macro columns** flank `centreColumn` symmetrically:
  - Top title caption: `"YIN"` (celadon, Barlow SemiBold) with subtle `"陰"` (Shippori Mincho, muted celadon) beside it — or `"YIN · 陰"` / `"YANG · 陽"` rendered cleanly via `EditorDrawing` so the header serif connects visually to the stage.
  - Macro rotary slider (`yinMacro`, `yangMacro`) with **ALWAYS-VISIBLE** `%` value box below (`alpha = 1.0f` at rest, directly clickable to type exact percentage; remove the fade-out timer logic in `PluginEditor`).
  - Foot caption below value box: `"ODD HARMONICS"` / `"EVEN HARMONICS"` (`textCaption`, `textMuted`).
- **Center Column — 2-tier vertical stack**:
  1. **Upper tier — Harmonic Preview + Balance/Link bar**:
     - `previewWell`: recessed dark well (`height = jlimit(112, 184, stageArea.getHeight() * 36 / 100)`). Upper ~58% draws the 1-cycle dry (dashed) vs wet (solid) harmonic waveform; lower ~42% draws the 6 harmonic bars (`H2`, `H3`, `H4`, `H5`, `H6`, `H7`) with `10.5 px` labels.
     - `space8` gap.
     - `balanceRow` (`height = controlHeight = 32`): left side has compact `28x28` geometric Taiji balance emblem + live balance text (`"YIN +54 %"` / `"CENTER"` / `"BYPASSED"`); right side has `linkKnob` (`width = jlimit(76, 92, ...)`, `height = 32`). Verify zero overlap between emblem, balance text, and `link` at `820x560`.
  2. **Subtle horizontal `giltRule` separator (`space12` vertical zone)** with tiny centered diamond (`4x4` rotated square).
  3. **Lower tier — Adjacent IN/OUT Level Bridge**:
     - Meter captions row (`height = captionHeight = 14`, `space4` gap): `"IN"` centered over `inputMeter`, `"OUT"` centered over `outputMeter` (neutral `textMuted` — **NOT** cyan/orange).
     - Adjacent meter cluster centered horizontally inside `centreColumn`:
       - `inputMeter` (`width = 16`)
       - Shared dBFS scale column (`width = 52` between the two meters: ticks on both sides + centered labels `+12`, `0`, `-12`, `-24`, `-36`, `-48`, `-60` — dynamically thinning minor labels if height `< 140 px` so zero text overlaps)
       - `outputMeter` (`width = 16`)
       - One continuous 1 px `giltRule` horizontal line at `0 dBFS` spanning across `inputMeter`, the scale ticks, and `outputMeter`.
       - Meter height fills remaining space down to `levelReadouts` (`~120 px` at `820x560`, `~256 px` at `1180x760`; always `>= 80 px`).
     - Bottom readout row (`height = 16`, `space6` below meters): `inputReadout` (`"IN -- dB"`), `deltaReadout` (`"Δ -- dB"`), `outputReadout` (`"OUT -- dB"`) in equal thirds of `centreColumn`, all using neutral `text` / `textMuted` palette tones (**NOT** YIN/YANG colors).

### Bottom Console Strip (`stripHeight = 96`)
3 clamped, clean groups inside one warm-ink panel with a top 1 px `giltRule` accent:
- **Group 1 (Left) — TRIM**: `INPUT`, `MIX`, `OUTPUT` (`width = jlimit(216, 264, ...)`). Each cell places caption on top, rotary knob (`~42..48 px`) in middle, readout (`18 px`) at bottom. `OUTPUT` track shows a warm-gilt segment from 12 o'clock to max + crisp `"TAPE"` micro-tag when `output > 0 dB` (and subtle `0 / TAPE` cue on the track).
- Vertical hairline divider (`stripDividerX`).
- **Group 2 (Center) — CHARACTER**: `PUNISH` and `ANALOG`, each clamped to `width = jlimit(94, 116, ...)` and `height = 32`, separated by `space8`, centered vertically with the strip controls and horizontally inside the middle bay so excess width at `1180 px` becomes balanced whitespace rather than stretched bars.
- Vertical hairline divider (`matchDividerX`).
- **Group 3 (Right) — LEVEL MATCH (unified pair)**: `AUTO GAIN` toggle (`width = jlimit(104, 116, ...)`, `height = 32`) placed immediately left of the recessed `compensationReadout` well (`width = jlimit(92, 108, ...)`, `height = 32`, `space8` gap), with `"MATCH"` caption centered directly above the readout well. When `AUTO GAIN` is OFF, dim `compensationReadout` text (`textMuted.withAlpha(0.45f)`) so the link between `AUTO GAIN` and `MATCH` is immediate.

---

## 6. Formula-Driven Harmonic Preview (`Source/UI/HarmonicPreview.h`, `Source/UI/HarmonicPreview.cpp`)

Register `Source/UI/HarmonicPreview.cpp` in `CMakeLists.txt` under `target_sources(YinYeng PRIVATE ...)`. Pure UI class (**NOT** a `juce::Component`).

```cpp
struct Params {
    double yin = 0.0;
    double yang = 0.0;
    double inputDb = 0.0;
    double mix = 1.0;
    double outputDb = 0.0;
    bool punish = false;
    bool analogFinish = false;
    bool bypassed = false;
};

struct Snapshot {
    std::array<float, 64> dryWave{};
    std::array<float, 64> wetWave{};
    std::array<float, 6> harmonics{}; // H2..H7 in [0, 1]
};

static Snapshot compute(const Params& p) noexcept;
static void paint(juce::Graphics&, juce::Rectangle<int> bounds,
                  const YinYengLookAndFeel&, const Snapshot&, const Params&);
```

Deterministic transfer approximation matching YinYeng's real DSP behavior (`HarmonicEngine.h` + `YinYengDSP.cpp`):
1. Base probe: `theta = 2 * pi * k / 64`, `s = sin(theta)`, `dryWave[k] = s`.
2. If `p.bypassed`, set `wetWave = dryWave` and all `harmonics = 0.0f`.
3. Otherwise:
   - `inDrive = clamp(pow(10.0, p.inputDb / 40.0), 0.35, 2.2) * (p.punish ? 1.85 : 1.0)`
   - `x = 0.65 * inDrive * s`
   - **Odd (YIN) residual** (strictly odd `f(-x) = -f(x)` -> ONLY H3, H5, H7):
     `uOdd = tanh(x * (1.0 + p.yin))`
     `oddRes = p.yin * (0.44 * tanh(1.45 * uOdd) - 0.36 * uOdd + 0.14 * uOdd * uOdd * uOdd)`
     When `p.punish` is true, scale `oddRes /= 1.35` so extra drive curvature dominates without blowing out amplitude.
   - **Even (YANG) residual** (strictly even `f(-x) = +f(x)`, DC-centered across the 64 samples -> ONLY H2, H4, H6):
     `uEven = tanh(x * (1.0 + p.yang))`
     `rawEven[k] = p.yang * (0.38 * uEven * uEven + 0.14 * uEven * uEven * uEven * uEven)`
     Subtract mean of `rawEven` across all 64 samples so DC = 0.
     (Apply the same `/ 1.35` residual compensation when `p.punish` is true if needed to stay balanced with odd.)
   - Blend: `y = s + p.mix * (oddRes + evenRes)`.
   - **Tape stage (`p.outputDb > 0.05`)**:
     `tapeDrive = pow(10.0, min(p.outputDb, 24.0) / 40.0)`
     `norm = tanh(tapeDrive / 0.85)`
     `y = 0.85 * tanh(y * tapeDrive / 0.85) / norm`
   - Soft-normalize peak of `wetWave` (soft ceiling at `1.25`) so it stays inside the waveform plot without clipping out of the well.
   - Compute exact 64-point real DFT magnitudes for fundamental `H1` and harmonics `H2..H7` (`n = 2..7`).
   - When `p.analogFinish` is true, apply gentle analog HF damping: `H6 *= 0.88`, `H7 *= 0.80`.
   - Convert `20.0 * log10(Hn / max(H1, 1e-4))` linearly to `[0, 1]` over `[-54 dB, -6 dB]`.

Caching & invalidation:
- Cache `HarmonicPreview::Snapshot` inside `YinYengAudioProcessorEditor`.
- Recompute and `repaint(layout.balanceRepaintArea())` whenever `yin`, `yang`, `input`, `mix`, `output`, `punish`, `analogFinish`, `link`, or `bypass` changes, and in `timerCallback()` if the parameter signature changed due to automation/preset recall.
- Note: ensure `layout.balanceRepaintArea()` covers `previewWell`, `balanceEmblem`, `balanceValueArea`, and the separator/row area painted from live parameters.

---

## 7. LookAndFeel, Meter & Editor Details

- **Files modified**: `Source/UI/LookAndFeel.{h,cpp}`, `Source/UI/Meter.{h,cpp}`, `Source/UI/EditorDrawing.{h,cpp}`, `Source/PluginEditor.{h,cpp}`.
- **YIN macro knob**: matte Sumi ceramic cap (`sumiCapTop` -> `sumiCapBottom`), subtle machined stepped outer bezel, single 45-deg top-left highlight rim, calibrated 21-tick ring (major ticks at 0/25/50/75/100%), luminous Celadon (`yin`) arc & recessed pointer indicator.
- **YANG macro knob**: identical geometry, bevel, tick ring, and 45-deg light direction, with warm Kiln Porcelain cap (`porcelainCapTop` -> `porcelainCapBottom`), dark sumi-ink recessed pointer (`porcelainPointer`), and warm Gilt (`yang`) outer arc.
- **Bypass dimming**: pass `bypassed` state into `LookAndFeel` (or apply transparency layer on stage knobs + preview + balance emblem) so YIN/YANG dials dim consistently with `BYPASSED` state.
- **Always-visible macro value boxes**: remove `macroReadoutFrames`, `showMacroReadout`, `updateMacroReadouts`, and `MacroInputWatcher` fade logic in `PluginEditor`; keep `yinMacro` and `yangMacro` text boxes visible (`alpha = 1.0f`) and editable at all times, styled cleanly in `LookAndFeel::createSliderTextBox`.
- **Meters (`Meter.cpp`)**: neutral `meterFill` bar over recessed `meterTrack` well, horizontal LED-ladder segmentation, crisp 0 dBFS line, vermilion `alert` cells above 0 dBFS + 1-second clip cap hold, white peak hold marker. Keep repaint stopping in silence (`testMeterStopsRepaintingInSilence`).
- **Toggles**: hardware keycap with crisp 1 px border and recessed circular indicator; `PUNISH` lights vermilion (`alert`), `LINK` / `ANALOG` / `AUTO GAIN` light neutral warm ivory (`activeNeutral`), `BYPASS` lights muted warm amber/ivory border + clear active badge.
- **`AUTO GAIN` + `MATCH` coupling**: when `AUTO GAIN` is OFF, dim `compensationReadout` text (`palette.textMuted.withAlpha(0.45f)`).
- **`OUTPUT > 0 dB` tape cue**: warm gilt (`yang`) track arc segment from 12 o'clock to max + crisp `"TAPE"` micro-tag when `output > 0 dB`.

---

## 8. Contract Tests Updates (`Tests/EditorContractTests.cpp`)

Update **ONLY** tests whose assertions encode the intentionally replaced old UX:
1. `testMacroPercentOnlyShowsWhileMoving` -> replace with `testMacroPercentIsAlwaysVisibleAndEditable`: verify `alpha == 1.0f` at rest, text box receives clicks, reflects preset/drag/host updates, and dims when linked/bypassed as designed.
2. `testReadoutsUseTheDefaultPalette` -> verify `inputReadout` and `outputReadout` use neutral meter/text palette colors (distinct from `yin`/`yang` accents), and `compensationReadout` dims when `autoGain` is off.
3. `testBalanceGaugeIsClearAndCentred` -> verify new 2-tier center column (top `previewWell` + `balanceRow`/`link`, bottom adjacent `inputMeter` + shared scale + `outputMeter`, `outputMeter.getX() - inputMeter.getRight() <= 72`, zero overlaps at all 5 sizes).
4. `testStripSharesOnePanel` -> verify 3-group bottom strip (`INPUT/MIX/OUTPUT` left, `PUNISH/ANALOG` center with width `<= 124 px` even at `1180x760`, `AUTO GAIN` + `compensationReadout` paired right of `matchDividerX`, all heights `>= 32`).
5. `testDarkThemeIsReadable` -> extend to also verify `meterFill` vs `surfaceWell`, `porcelainPointer` vs `porcelainCapTop/Bottom`, and `yin` vs `sumiCapTop` `>= 4.5:1`.

Add new test:
6. `testHarmonicPreviewReflectsParametersAndInvalidates`:
   - YIN-only -> odd harmonics (`H3`) dominate even (`H2`).
   - YANG-only -> even harmonics (`H2`) dominate odd (`H3`).
   - Bypass -> zero harmonics, `wetWave == dryWave`.
   - Punish / `outputDb > 0` -> higher harmonic magnitude than off.
   - Parameter changes invalidate `previewWell`.

Keep ALL existing invariants: 18 required IDs, Tab focus order, equal/balanced macros (`width >= size.x / 5`), no overlap across 5 sizes, header single row, meter clip hold & silence stop-repaint, preset browser factory/user recall, linked YANG dimming.

---

## 9. Execution & Verification Checklist

1. **Phase 1 — Archive baseline & Style Tile check**
   - Copy current `docs/yinyeng-ui.png` to `docs/ui-skins/2026-12-29-east-asian-minimal/before.png`.
   - Verify palette, dial materiality, preview, and meter style cleanly before final polish.
2. **Phase 2 — Full Implementation**
   - Implement `Palette.{h,cpp}`, `Tokens.h`, `HarmonicPreview.{h,cpp}` (registered in `CMakeLists.txt`), `EditorLayout.{h,cpp}`, `EditorDrawing.{h,cpp}`, `LookAndFeel.{h,cpp}`, `Meter.{h,cpp}`, `PluginEditor.{h,cpp}`, and `Tests/EditorContractTests.cpp`.
3. **Phase 3 — Snapshots & Rubric**
   - `cmake --build build-v018 --parallel` (0 new warnings).
   - `ctest --test-dir build-v018 --output-on-failure` (all tests pass).
   - `build-v018/YinYengUIShot build-v018/uishots-new` (generates all 6 PNGs: `min`, `default`, `max`, `150pct`, `preset`, `bypass`).
   - Inspect all rendered PNGs for legibility, alignment, balance, contrast, zero clipping, and absence of fallback fonts.
   - Score honestly on the 6-item rubric in `/Users/sungha/dev/audio/knowledge/ui/design-quality-rubric.md` (avg `>= 4.0`, no item `< 3`; at most 2 polish passes).
   - Save `docs/ui-skins/2026-12-29-east-asian-minimal/REVIEW.md`, `before.png`, `after.png` (new `preset` shot), and `diff.png` via `python3 tools/golden_compare.py docs/ui-skins/2026-12-29-east-asian-minimal/before.png docs/ui-skins/2026-12-29-east-asian-minimal/after.png --diff=docs/ui-skins/2026-12-29-east-asian-minimal/diff.png` (exit 1 is expected when comparing before vs after).
4. **Phase 4 — Golden & Host Gates**
   - Update `Tests/golden/*.png` and `docs/yinyeng-ui.png` from final build.
   - Verify `tools/ui-golden.sh build-v018` exits `0` (`worst_delta=0`).
   - Verify `git diff --check` exits `0`.
   - Run VST3 gates:
     - `/Users/sungha/.local/bin/pluginval --strictness-level 10 --validate build-v018/YinYeng_artefacts/Release/VST3/YinYeng.vst3`
     - `/Users/sungha/dev/audio/roadtest/build/roadtest_artefacts/Release/roadtest build-v018/YinYeng_artefacts/Release/VST3/YinYeng.vst3`
   - Do **NOT** commit or push. Report files changed, rendered snapshot paths, every command run with exit code, any failure output verbatim, and unverified items (AU installed bundle, DAW live screen, listening).
