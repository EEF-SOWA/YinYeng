# YinYeng Commercial Redesign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Rebuild YinYeng as a commercial-quality, level-matched vocal and drum presence processor with premium two-macro UI, three quality modes, and 24 curated presets.

**Architecture:** Keep the host-independent audio core separate from JUCE. Split harmonic generation, level matching, and preset data into focused modules, while `PluginProcessor` owns oversampling, latency alignment, host parameters, and state; `PluginEditor` only renders and binds the product workflow.

**Tech Stack:** C++20, JUCE 8.0.14, CMake 3.22+, APVTS, `juce::dsp::Oversampling`, CTest, pluginval, auval, Ableton Live.

---

## File map

- Create `Source/DSP/HarmonicEngine.h`: odd/even transfer models, macro mapping, transient and spectral control.
- Create `Source/DSP/HarmonicEngine.cpp`: allocation-free harmonic processing implementation.
- Create `Source/DSP/LevelMatcher.h`: host-independent weighted level estimator and bounded gain controller.
- Create `Source/DSP/LevelMatcher.cpp`: Auto Gain analysis and smoothing.
- Modify `Source/DSP/YinYengDSP.h`: new eight-parameter DSP contract and composed processing state.
- Modify `Source/DSP/YinYengDSP.cpp`: pre/post emphasis, DC safety, dry/wet, and module orchestration.
- Create `Source/Presets/FactoryPresets.h`: immutable preset schema and lookup API.
- Create `Source/Presets/FactoryPresets.cpp`: 24 factory preset definitions.
- Modify `Source/PluginProcessor.h`: three prepared quality paths, click-free transitions, meters, state helpers.
- Modify `Source/PluginProcessor.cpp`: stable APVTS layout, quality routing, state, user presets, bypass.
- Rewrite `Source/PluginEditor.h`: two macros, secondary controls, meters, preset browser, accessibility.
- Rewrite `Source/PluginEditor.cpp`: modern Yin-Yang rendering, responsive layout, bindings.
- Modify `Tests/DSPTests.cpp`: parity, program dependence, transient, safety, and block invariance tests.
- Modify `Tests/PluginTests.cpp`: quality, aliasing, latency, Auto Gain, automation, state, and preset tests.
- Modify `Tests/UIShot.cpp`: render minimum/default/maximum editor sizes.
- Create `Tests/FactoryPresetTests.cpp`: preset count, identity, range, and category coverage.
- Create `Tests/LevelMatcherTests.cpp`: convergence, pumping, silence, and bounds tests.
- Modify `CMakeLists.txt`: compile new modules and register focused tests.
- Modify `TEST_REPORT.md`: record fresh evidence only after validation.

## Working rules

- Preserve all unrelated pre-existing dirty-worktree changes. Before each commit, stage only the files named by that task and inspect `git diff --cached`.
- Execute in an isolated worktree created with `using-git-worktrees` when implementation begins.
- Do not install, sign, notarize, or create an installer.
- Treat source compilation, automated tests, validators, UI renders, and Ableton behavior as separate evidence.

### Task 1: Lock the new public contract with failing tests

**Files:**
- Modify: `Tests/DSPTests.cpp`
- Modify: `Tests/PluginTests.cpp`
- Modify: `Source/DSP/YinYengDSP.h`

- [ ] **Step 1: Replace legacy algorithm-loop expectations with the new DSP contract test**

Add a focused test helper and contract case to `Tests/DSPTests.cpp`:

```cpp
void requireNear(float actual, float expected, float tolerance, const char* message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}

yinyeng::Parameters contract;
contract.yin = 0.75f;
contract.yang = 0.60f;
contract.inputDb = -3.0f;
contract.mix = 0.80f;
contract.outputDb = 1.0f;
contract.autoGain = true;
contract.bypass = false;
processor.setParameters(contract);
const auto normalized = processor.getParameters();
requireNear(normalized.yin, 0.75f, 1.0e-6f, "YIN contract changed");
requireNear(normalized.yang, 0.60f, 1.0e-6f, "YANG contract changed");
require(normalized.autoGain, "Auto Gain contract changed");
```

- [ ] **Step 2: Add the expected host parameter-ID test**

In `Tests/PluginTests.cpp`, collect IDs and require exactly this ordered set:

```cpp
const std::vector<juce::String> expected {
    "yin", "yang", "input", "mix", "output", "autoGain", "quality", "bypass"
};
std::vector<juce::String> actual;
for (auto* parameter : processor->getParameters())
    actual.push_back(dynamic_cast<juce::RangedAudioParameter&>(*parameter).getParameterID());
require(actual == expected, "public parameter contract does not match the approved design");
```

- [ ] **Step 3: Run the tests and verify the contract fails to compile**

Run:

```bash
cmake -S . -B build-core -DYINYENG_BUILD_PLUGIN=OFF
cmake --build build-core --parallel 4
```

Expected: FAIL because `Parameters` does not yet contain `yin`, `yang`, `inputDb`, `mix`, `outputDb`, `autoGain`, and `bypass`.

- [ ] **Step 4: Replace the public DSP parameter structure**

In `Source/DSP/YinYengDSP.h`, replace the legacy public fields and algorithm enums with:

```cpp
struct Parameters {
    float yin = 0.0f;
    float yang = 0.0f;
    float inputDb = 0.0f;
    float mix = 1.0f;
    float outputDb = 0.0f;
    bool autoGain = true;
    bool bypass = false;
};
```

Update `setParameters()` normalization to clamp macros and mix to `[0, 1]`, trims to `[-24, 24]`, and replace non-finite values with defaults.

- [ ] **Step 5: Build the host-independent test target**

Run: `cmake --build build-core --parallel 4`

Expected: the new contract compiles; remaining DSP assertions may fail until later tasks, but no legacy enum references remain.

- [ ] **Step 6: Commit the contract**

```bash
git add Source/DSP/YinYengDSP.h Tests/DSPTests.cpp Tests/PluginTests.cpp
git commit -m "test: lock YinYeng two-macro contract"
```

### Task 2: Implement the measured YIN/YANG harmonic engine

**Files:**
- Create: `Source/DSP/HarmonicEngine.h`
- Create: `Source/DSP/HarmonicEngine.cpp`
- Modify: `Tests/DSPTests.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add spectral parity and level-dependence tests**

Use coherent 375 Hz fixtures and the existing `toneMagnitude()` helper. Require YIN's odd products to dominate and YANG's even products to dominate:

```cpp
const auto h2 = toneMagnitude(output, warmup, analysis, 750.0f, 48000.0f);
const auto h3 = toneMagnitude(output, warmup, analysis, 1125.0f, 48000.0f);
require(h3 > h2 * 4.0f, "YIN leaked excessive even harmonics");

const auto evenH2 = toneMagnitude(yangOutput, warmup, analysis, 750.0f, 48000.0f);
const auto evenH3 = toneMagnitude(yangOutput, warmup, analysis, 1125.0f, 48000.0f);
require(evenH2 > evenH3 * 2.0f, "YANG did not favor even harmonics");
```

Render at input amplitudes `0.05f`, `0.25f`, and `0.8f`; require finite output and require the high-level incremental harmonic ratio to remain bounded rather than growing linearly.

- [ ] **Step 2: Run the focused DSP test and verify failure**

Run: `ctest --test-dir build-core -R YinYengDSPTests --output-on-failure`

Expected: FAIL on the new parity or program-dependence assertion.

- [ ] **Step 3: Define the harmonic engine interface**

Create `Source/DSP/HarmonicEngine.h`:

```cpp
namespace yinyeng {
class HarmonicEngine {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void setMacros(float yin, float yang) noexcept;
    float process(float input, bool leftChannel) noexcept;
private:
    struct ChannelState { float fast = 0.0f; float slow = 0.0f; float dcX = 0.0f; float dcY = 0.0f; };
    std::array<ChannelState, 2> channels{};
    double sampleRate = 48000.0;
    float yinMacro = 0.0f;
    float yangMacro = 0.0f;
};
}
```

- [ ] **Step 4: Implement normalized polynomial residual generation**

In `HarmonicEngine.cpp`, compute bounded `x = tanh(input * drive)`, derive centered polynomial residuals, and mix them with program-dependent envelopes:

```cpp
const float x2 = x * x;
const float odd3 = x * (4.0f * x2 - 3.0f);
const float odd5 = x * (16.0f * x2 * x2 - 20.0f * x2 + 5.0f);
const float even2 = 2.0f * x2 - 1.0f;
const float even4 = 8.0f * x2 * x2 - 8.0f * x2 + 1.0f;
const float oddDelta = yinGain3 * odd3 + yinGain5 * odd5;
const float evenDelta = yangGain2 * even2 + yangGain4 * even4;
```

Subtract each path's zero-input constant, scale the generated delta by tuned macro curves, high-pass the asymmetric delta, and return `input + oddDelta + evenDelta`. Do not allocate or branch on UI state per sample.

- [ ] **Step 5: Register the source and run DSP tests**

Add `Source/DSP/HarmonicEngine.cpp` to `YinYengDSP` in `CMakeLists.txt`.

Run:

```bash
cmake -S . -B build-core -DYINYENG_BUILD_PLUGIN=OFF
cmake --build build-core --parallel 4
ctest --test-dir build-core -R YinYengDSPTests --output-on-failure
```

Expected: PASS with printed harmonic magnitudes and no parity, finite, or bounds failure.

- [ ] **Step 6: Commit the engine**

```bash
git add Source/DSP/HarmonicEngine.h Source/DSP/HarmonicEngine.cpp Tests/DSPTests.cpp CMakeLists.txt
git commit -m "feat: add program-dependent odd even engine"
```

### Task 3: Add frequency and transient shaping around the engine

**Files:**
- Modify: `Source/DSP/YinYengDSP.h`
- Modify: `Source/DSP/YinYengDSP.cpp`
- Modify: `Tests/DSPTests.cpp`

- [ ] **Step 1: Add bass-preservation and transient-preservation tests**

Render equal-amplitude 80 Hz and 2 kHz tones at full macros and require the generated low-bass residual to be below the presence-band residual. Render an impulse followed by a decaying 180 Hz sinusoid and require the first-sample peak to retain at least 85% of the dry peak while processed RMS increases.

```cpp
require(lowResidualRms < presenceResidualRms * 0.65f,
        "frequency shaping over-excited low bass");
require(processedPeak >= dryPeak * 0.85f,
        "transient-aware processing removed the attack");
require(processedTailRms > dryTailRms,
        "YIN did not add sustain density");
```

- [ ] **Step 2: Verify the new tests fail**

Run: `ctest --test-dir build-core -R YinYengDSPTests --output-on-failure`

Expected: FAIL on bass residual or transient retention.

- [ ] **Step 3: Compose pre-emphasis and transient envelopes in `Processor`**

Add fixed one-pole low-frequency extraction plus fast/slow absolute envelopes per channel. Feed the harmonic engine:

```cpp
const float low = lowpass.process(input);
const float presenceInput = input - low * 0.72f;
const float attack = std::max(0.0f, fastEnvelope - slowEnvelope);
const float yinInput = presenceInput * (1.0f - 0.30f * attack);
const float yangInput = presenceInput * (1.0f + 0.20f * attack);
```

Add the generated residual back to the untouched full-band dry signal. Keep filters and envelopes channel-local.

- [ ] **Step 4: Run block-size invariance and full DSP tests**

Run: `ctest --test-dir build-core --output-on-failure`

Expected: `YinYengDSPTests` PASS for single-block and split-block processing.

- [ ] **Step 5: Commit shaping**

```bash
git add Source/DSP/YinYengDSP.h Source/DSP/YinYengDSP.cpp Tests/DSPTests.cpp
git commit -m "feat: preserve bass and transients in harmonic path"
```

### Task 4: Build and test the Auto Gain module

**Files:**
- Create: `Source/DSP/LevelMatcher.h`
- Create: `Source/DSP/LevelMatcher.cpp`
- Create: `Tests/LevelMatcherTests.cpp`
- Modify: `Source/DSP/YinYengDSP.h`
- Modify: `Source/DSP/YinYengDSP.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Create failing convergence and pumping tests**

Test a 6 dB artificial wet gain and require convergence near `0.5` without exceeding the approved correction range:

```cpp
yinyeng::LevelMatcher matcher;
matcher.prepare(48000.0);
for (int i = 0; i < 48000 * 3; ++i)
    matcher.observe(0.2f * std::sin(i * 0.1f), 0.4f * std::sin(i * 0.1f));
require(std::abs(matcher.currentGain() - 0.5f) < 0.06f,
        "Auto Gain did not converge to a fair comparison");
require(matcher.currentGain() >= 0.25f && matcher.currentGain() <= 4.0f,
        "Auto Gain exceeded its 12 dB correction bound");
```

Alternate impulses and silence; require per-sample gain change below `0.0005f`. Feed silence and require finite unity gain.

- [ ] **Step 2: Register and run the missing test target**

Add `YinYengLevelMatcherTests` in `CMakeLists.txt`, then run:

```bash
cmake -S . -B build-core -DYINYENG_BUILD_PLUGIN=OFF
cmake --build build-core --parallel 4
```

Expected: FAIL because `LevelMatcher` is not defined.

- [ ] **Step 3: Implement the level matcher**

Expose this interface:

```cpp
class LevelMatcher {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void observe(float dry, float wet) noexcept;
    float processGain(bool enabled) noexcept;
    float currentGain() const noexcept { return gain; }
    float compensationDb() const noexcept;
private:
    float dryEnergy = 1.0e-9f;
    float wetEnergy = 1.0e-9f;
    float gain = 1.0f;
    float analysisCoefficient = 0.0f;
    float gainCoefficient = 0.0f;
};
```

Use high-passed or simple perceptually weighted squared energy, a 400 ms analysis time, a slower gain smoother, silence gating, and `[-12, +12] dB` correction bounds.

- [ ] **Step 4: Integrate the matcher per channel pair**

Observe the dry full-band sample and pre-mix processed sample, calculate one linked stereo correction, apply it only to the wet path, then perform dry/wet mixing. Smooth Auto Gain enable/disable rather than resetting the estimate.

- [ ] **Step 5: Run all core tests**

Run:

```bash
cmake --build build-core --parallel 4
ctest --test-dir build-core --output-on-failure
```

Expected: both `YinYengDSPTests` and `YinYengLevelMatcherTests` PASS.

- [ ] **Step 6: Commit Auto Gain**

```bash
git add Source/DSP/LevelMatcher.h Source/DSP/LevelMatcher.cpp Source/DSP/YinYengDSP.h Source/DSP/YinYengDSP.cpp Tests/LevelMatcherTests.cpp CMakeLists.txt
git commit -m "feat: add bounded perceived level matching"
```

### Task 5: Replace host parameters and implement Eco/Normal/High paths

**Files:**
- Modify: `Source/PluginProcessor.h`
- Modify: `Source/PluginProcessor.cpp`
- Modify: `Tests/PluginTests.cpp`

- [ ] **Step 1: Extend failing plug-in tests for quality and latency**

Render quality choice `0`, `1`, and `2`. Require positive, identical reported latency and decreasing measured alias energy:

```cpp
require(eco.latency == normal.latency && normal.latency == high.latency,
        "quality mode changed reported latency");
require(normal.aliasEnergy < eco.aliasEnergy * 0.90f,
        "Normal did not improve alias rejection");
require(high.aliasEnergy < normal.aliasEnergy * 0.90f,
        "High did not improve alias rejection");
```

Switch `0→1→2→0` during a 997 Hz render and retain the existing discontinuity threshold test.

- [ ] **Step 2: Verify the plug-in tests fail**

Configure from an ampersand-free symlink path as already required by this repository's JUCE post-build limitation, then run `YinYengPluginTests`.

Expected: FAIL because the host exposes only two oversampling choices and legacy IDs.

- [ ] **Step 3: Create the stable eight-parameter APVTS layout**

Replace `createParameterLayout()` with:

```cpp
result.push_back(std::make_unique<P>("yin", "YIN", range01, 0.0f));
result.push_back(std::make_unique<P>("yang", "YANG", range01, 0.0f));
result.push_back(std::make_unique<P>("input", "Input", rangeDb, 0.0f, "dB"));
result.push_back(std::make_unique<P>("mix", "Mix", range01, 1.0f));
result.push_back(std::make_unique<P>("output", "Output", rangeDb, 0.0f, "dB"));
result.push_back(std::make_unique<juce::AudioParameterBool>("autoGain", "Auto Gain", true));
result.push_back(std::make_unique<juce::AudioParameterChoice>(
    "quality", "Quality", juce::StringArray { "Eco", "Normal", "High" }, 1));
result.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Bypass", false));
```

- [ ] **Step 4: Prepare 2x, 4x, and 8x paths with common latency**

Replace the duplicated members with a three-element `QualityPath` array containing the oversampler, `yinyeng::Processor`, compensation delay, and scratch buffer. Create 1, 2, and 3 oversampling stages. Report the maximum latency and delay the lower modes to match it.

- [ ] **Step 5: Generalize click-free quality switching**

Run the active and requested paths in parallel during a 15 ms equal-power crossfade. On rapid reversal, retain both prepared states and reverse the target without resetting the currently audible path.

- [ ] **Step 6: Run plug-in and core tests**

Run:

```bash
ctest --test-dir build-plugin -R 'YinYeng(DSP|LevelMatcher|Plugin)Tests' --output-on-failure
```

Expected: all named tests PASS; output reports Eco, Normal, and High alias measurements and a single latency value.

- [ ] **Step 7: Commit host and quality modes**

```bash
git add Source/PluginProcessor.h Source/PluginProcessor.cpp Tests/PluginTests.cpp
git commit -m "feat: add stable parameters and three quality modes"
```

### Task 6: Add fair bypass, metering, state, and preset infrastructure

**Files:**
- Create: `Source/Presets/FactoryPresets.h`
- Create: `Source/Presets/FactoryPresets.cpp`
- Create: `Tests/FactoryPresetTests.cpp`
- Modify: `Source/PluginProcessor.h`
- Modify: `Source/PluginProcessor.cpp`
- Modify: `Tests/PluginTests.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add failing preset and state tests**

Require exactly 24 unique factory presets, category counts `6/6/4/4/4`, finite in-range values, and unique value tuples. In the plug-in test, set all eight public parameters, serialize, restore into a fresh processor, and compare normalized values within `1.0e-6f`.

```cpp
require(yinyeng::presets::all().size() == 24, "factory bank must contain 24 presets");
require(categoryCount("Vocal") == 6 && categoryCount("Drum") == 6,
        "factory preset category coverage changed");
```

- [ ] **Step 2: Add a failing latency-aligned bypass test**

Toggle bypass during a continuous tone. Compare the bypassed path with a dry reference delayed by `getLatencySamples()` and require maximum aligned error below `1.0e-4f` after the transition. Require transition steps to remain within the quality-switch discontinuity threshold.

- [ ] **Step 3: Define immutable factory preset data**

Create:

```cpp
enum class PresetCategory { vocal, drum, bus, instrument, creative };
struct FactoryPreset {
    const char* name;
    PresetCategory category;
    float yin, yang, inputDb, mix, outputDb;
    bool autoGain;
    int quality;
};
std::span<const FactoryPreset> all() noexcept;
```

Populate the approved 24 names. Tune initial values conservatively; detailed audition changes occur in Task 9 while the schema and count remain stable.

- [ ] **Step 4: Implement state and user-preset representation**

Keep APVTS XML/binary state for public parameters. Add a `PRESETS` child `ValueTree` containing user preset name and the eight parameter values. Validate all loaded values through the parameter ranges before applying them.

- [ ] **Step 5: Add lock-free UI meter snapshots**

Expose atomics for input peak, output peak, and Auto Gain compensation dB. The audio callback only stores values; the editor polls them on a timer. Use a decay coefficient in the processor and never allocate in the callback.

- [ ] **Step 6: Implement latency-aligned soft bypass**

Maintain a preallocated dry delay at the maximum quality latency and equal-power crossfade between delayed dry and processed output over 10 ms. Automating bypass must not call `suspendProcessing()` or rebuild oversamplers.

- [ ] **Step 7: Run preset and plug-in tests**

Run:

```bash
cmake --build build-plugin --parallel 4
ctest --test-dir build-plugin -R 'YinYeng(FactoryPreset|Plugin)Tests' --output-on-failure
```

Expected: preset count/category/state tests and bypass transition tests PASS.

- [ ] **Step 8: Commit infrastructure**

```bash
git add Source/Presets Tests/FactoryPresetTests.cpp Source/PluginProcessor.h Source/PluginProcessor.cpp Tests/PluginTests.cpp CMakeLists.txt
git commit -m "feat: add presets state meters and fair bypass"
```

### Task 7: Build the premium two-macro editor test-first

**Files:**
- Rewrite: `Source/PluginEditor.h`
- Rewrite: `Source/PluginEditor.cpp`
- Modify: `Tests/UIShot.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Extend the renderer to capture three sizes**

Render `{820, 560}`, `{980, 640}`, and `{1180, 760}` to distinct PNG files. For each image, require nonzero dimensions and a non-transparent center pixel:

```cpp
for (const auto [width, height] : sizes) {
    editor->setSize(width, height);
    editor->resized();
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
    if (!image.isValid() || image.getWidth() != width || image.getHeight() != height)
        return 1;
}
```

- [ ] **Step 2: Add an editor component contract test**

Give controls stable component IDs: `yinMacro`, `yangMacro`, `input`, `mix`, `output`, `autoGain`, `quality`, `bypass`, `presetBrowser`, `inputMeter`, `outputMeter`, and `compensationReadout`. Recursively locate and require each ID in `Tests/UIShot.cpp`.

- [ ] **Step 3: Build and verify the UI contract fails**

Run: `cmake --build build-plugin --target YinYengUIShot --parallel 4`

Expected: build succeeds but the UI executable exits nonzero because the new component IDs are absent.

- [ ] **Step 4: Replace the editor component model**

In `PluginEditor.h`, keep only two large rotary sliders, three small rotary sliders, three state controls, preset controls, meter components, attachments, and a 30 Hz UI timer. Remove legacy algorithm selectors and the ten-element slider arrays.

- [ ] **Step 5: Implement the responsive modern Yin-Yang layout**

Use a normalized layout with a header, central macro field, side meters, and lower utility strip. The two macro bounds must remain equal-sized and interlocking at every supported size. Use JUCE vector drawing only; do not add external raster dependencies.

- [ ] **Step 6: Implement interaction and accessibility behavior**

For every rotary control set direct text entry, double-click default, Shift-sensitive fine adjustment, keyboard focus, accessible title, and concise tooltip. Bind through APVTS attachments. Poll meter atomics and repaint only meter/readout bounds.

- [ ] **Step 7: Render and inspect all three images**

Run `YinYengUIShot` to generate `yinyeng-ui-min.png`, `yinyeng-ui-default.png`, and `yinyeng-ui-max.png`. Inspect the real PNGs for clipping, unreadable labels, overlaps, weak contrast, and broken macro balance; fix issues and rerender until all three are clean.

- [ ] **Step 8: Commit the editor**

```bash
git add Source/PluginEditor.h Source/PluginEditor.cpp Tests/UIShot.cpp CMakeLists.txt
git commit -m "feat: redesign editor around Yin Yang macros"
```

### Task 8: Tune and verify the 24 factory presets

**Files:**
- Modify: `Source/Presets/FactoryPresets.cpp`
- Modify: `Tests/FactoryPresetTests.cpp`
- Create: `Tests/PresetRenderTests.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add batch-render safety and identity tests**

Render every preset over vocal-like dual tones, kick envelopes, snare noise bursts, and drum-bus fixtures. Require finite output, peak below `4.0f`, RMS above silence, and a different fingerprint for every preset.

```cpp
require(std::isfinite(result.rms) && result.rms > 1.0e-5f,
        "factory preset silenced or invalidated the fixture");
require(result.peak <= 4.0f, "factory preset exceeded the development safety bound");
```

- [ ] **Step 2: Verify initial preset fingerprints expose duplicates or unsafe levels**

Run: `ctest --test-dir build-plugin -R YinYengPresetRenderTests --output-on-failure`

Expected: FAIL until all 24 presets have distinct, safe tunings on the fixtures.

- [ ] **Step 3: Tune presets by category**

Keep Vocal and Bus settings conservative, allow Drum presets stronger transient-weighted YANG or parallel Mix, and reserve extreme macro combinations for Creative. Keep Auto Gain on for all comparison-oriented presets; document any deliberate exception in the preset name and test.

- [ ] **Step 4: Run all preset and DSP tests**

Run:

```bash
ctest --test-dir build-plugin -R 'YinYeng(DSP|LevelMatcher|FactoryPreset|PresetRender)Tests' --output-on-failure
```

Expected: all tests PASS and print one line per preset with peak, RMS, and Auto Gain compensation.

- [ ] **Step 5: Commit preset tuning**

```bash
git add Source/Presets/FactoryPresets.cpp Tests/FactoryPresetTests.cpp Tests/PresetRenderTests.cpp CMakeLists.txt
git commit -m "feat: tune 24 vocal drum and bus presets"
```

### Task 9: Complete automated, validator, and real-render verification

**Files:**
- Modify: `TEST_REPORT.md`

- [ ] **Step 1: Run a clean core build and tests**

Run:

```bash
cmake -S . -B build-core-clean -DYINYENG_BUILD_PLUGIN=OFF -DYINYENG_BUILD_TESTS=ON
cmake --build build-core-clean --parallel 4
ctest --test-dir build-core-clean --output-on-failure
```

Expected: all core targets build with no warnings from project sources and every CTest passes.

- [ ] **Step 2: Run a clean full-format build from an ampersand-free path**

Run:

```bash
ln -sfn '/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng' /tmp/YinYengDev
cmake -S /tmp/YinYengDev -B /tmp/YinYengDev-build-plugin-clean -DYINYENG_BUILD_PLUGIN=ON -DYINYENG_BUILD_TESTS=ON
cmake --build /tmp/YinYengDev-build-plugin-clean --parallel 4
```

Expected: all targets compile and link. Do not copy plug-ins after build.

- [ ] **Step 3: Run the complete automated suite**

Run: `ctest --test-dir /tmp/YinYengDev-build-plugin-clean --output-on-failure`

Expected: every registered test passes, including DSP, LevelMatcher, FactoryPreset, PresetRender, and Plugin tests.

- [ ] **Step 4: Render and visually inspect the editor**

Generate all three UI sizes from the clean build and inspect the actual PNG files. Record the image paths and observed sizes in `TEST_REPORT.md`; do not treat a successful renderer exit as visual proof by itself.

- [ ] **Step 5: Run pluginval without installing**

Locate the bundle and validator without changing the machine, then run:

```bash
VST3_BUNDLE="$(find /tmp/YinYengDev-build-plugin-clean -type d -name 'YinYeng.vst3' -print -quit)"
PLUGINVAL_BIN="$(command -v pluginval || true)"
test -n "$VST3_BUNDLE"
if test -n "$PLUGINVAL_BIN"; then
    "$PLUGINVAL_BIN" --strictness-level 10 --validate "$VST3_BUNDLE"
else
    echo 'NOT RUN — pluginval executable is unavailable'
fi
```

Expected when pluginval is present: exit 0 with no crash, validation failure, state-restore failure, or automation failure. If absent, record the exact unavailability instead of claiming a pass. Record the validator version and bundle path when run.

- [ ] **Step 6: Run auval only through a non-install route if available**

If `auval` cannot discover the uninstalled AU, record `NOT RUN — AU not installed by explicit scope` instead of installing it. Do not weaken the scope by copying the AU to a Components folder.

- [ ] **Step 7: Update the evidence report**

Replace stale claims in `TEST_REPORT.md` with dated command/result sections for source build, CTest, UI render inspection, pluginval, and auval. Add explicit `Not performed: installation, signing, notarization, installer` entries.

- [ ] **Step 8: Commit automated verification evidence**

```bash
git add TEST_REPORT.md
git commit -m "docs: record YinYeng commercial validation"
```

### Task 10: Verify Ableton Live behavior without installation or signing

**Files:**
- Modify: `TEST_REPORT.md`

- [ ] **Step 1: Make the built VST3 available without copying it**

Use Ableton Live's supported custom VST3 folder or an existing development-folder scan path that points to the clean build artifact. Do not install the bundle into the system or user VST3 folder.

- [ ] **Step 2: Load and inspect the real plug-in UI**

Open the VST3 in Ableton Live, resize through minimum/default/maximum sizes, and compare the rendered editor against the three inspected PNGs. Record clipping, typography, meter, macro, and preset-browser results.

- [ ] **Step 3: Exercise realtime controls**

On representative vocal and drum clips, automate YIN, YANG, Mix, Auto Gain, Quality, and Bypass. Rapidly change Eco/Normal/High and reverse direction during playback. Expected: no clicks, zipper noise, silence, channel divergence, or obvious level jump.

- [ ] **Step 4: Verify level-matched listening behavior**

Perform level-matched bypass checks on vocal, kick, snare, and drum bus. Expected: increased presence is audible without a consistent loudness advantage; no unacceptable brittle highs, blurred bass, lost attack, or Auto Gain pumping.

- [ ] **Step 5: Verify preset and project restoration**

Load factory presets from every category, save one user preset, automate parameters, save the Ableton project, close it, reopen it, and compare every restored public parameter and user preset.

- [ ] **Step 6: Record Ableton evidence and remaining limitations**

Add the Ableton Live version, macOS version, VST3 artifact path, tested sample rate/block size, pass/fail for each behavior, and any listening caveat to `TEST_REPORT.md`. Keep installation and signing explicitly untested.

- [ ] **Step 7: Commit host-validation evidence**

```bash
git add TEST_REPORT.md
git commit -m "docs: record Ableton Live validation"
```

### Task 11: Final regression and scope audit

**Files:**
- Modify only if evidence is inaccurate: `TEST_REPORT.md`

- [ ] **Step 1: Inspect repository and staged state**

Run:

```bash
git status --short --branch
git diff --check
git log --oneline --decorate -12
```

Expected: no accidental build products or unrelated files staged; pre-existing user changes remain preserved or are explicitly accounted for.

- [ ] **Step 2: Re-run the clean automated suite after all UI and preset changes**

Run: `ctest --test-dir /tmp/YinYengDev-build-plugin-clean --output-on-failure`

Expected: all tests PASS with the final committed sources.

- [ ] **Step 3: Audit the approved acceptance criteria**

Check the design document section by section and ensure the report separately identifies: DSP measurement, level-matched listening, VST3/AU/Standalone build, automated tests, real UI render, pluginval, auval limitation, Ableton behavior, and the explicit absence of installation/signing.

- [ ] **Step 4: Commit only a necessary evidence correction**

If Step 3 reveals an inaccurate report, correct it and run:

```bash
git add TEST_REPORT.md
git commit -m "docs: finalize YinYeng verification evidence"
```

If no correction is needed, do not create an empty commit.
