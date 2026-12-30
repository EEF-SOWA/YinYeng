# YinYeng

[한국어](README.md) | **English**

YinYeng is a harmonic color plugin for macOS by EON Audio. Two macros add odd
and even harmonics that follow the program level. The full-band dry signal
stays intact and only the harmonic residual is added to it.

![YinYeng interface](docs/yinyeng-ui.png)

## Download

**[Download the latest release](https://github.com/EEF-SOWA/YinYeng/releases/latest)**

| Platform | File | Formats |
| --- | --- | --- |
| macOS (Universal 2, macOS 11 or later) | `YinYeng-macOS.zip` | VST3, AU, Standalone |
| Windows x64 | `YinYeng-Windows-x64.zip` | VST3, Standalone |

See `INSTALL.txt` in the ZIP for install steps. The macOS build is ad-hoc signed and not notarized, so macOS may block it the first time. The Windows build comes from GitHub Actions and has not been tested in a DAW.

## Highlights

- YIN adds odd harmonics (3rd, 5th) from a soft shaper and push-pull triode stage
- YANG adds even harmonics (2nd, 4th) from a polynomial and WDF diode cascade
- Antialiased (ADAA) drive with three oversampling tiers
- Auto Gain matches the processed level to the input
- Centre balance gauge and peak meters with clip hold
- 24 factory presets, plus user presets saved with the session
- Minimal single dark-theme editor

## Formats and requirements

- VST3, Audio Unit (`aufx Yy01 Eons`) and Standalone
- macOS 11 or later (declared minimum), mono or stereo
- Building needs CMake 3.22+, Python 3 and Xcode command line tools. CMake
  downloads JUCE, chowdsp_wdf and eon-platform on the first configure

## Controls

| Control | Range | Use |
|---|---:|---|
| YIN | 0 to 100% | Odd harmonic amount |
| YANG | 0 to 100% | Even harmonic amount |
| BALANCE | Display | Shows which macro leads, and by how much |
| LINK | On/off | YIN drives both macros; the stored YANG value returns when unlinked |
| INPUT | -24 to +24 dB | Drive into the harmonic stage |
| MIX | 0 to 100% | Parallel dry/wet blend |
| OUTPUT | -24 to +24 dB | Final trim; above 0 dB it drives a tape stage |
| AUTO GAIN | On/off | Level-matches the output; MATCH shows the gain applied |
| ANALOG | On/off | Adds high-frequency softening and a quiet noise floor |
| BYPASS | On/off | Latency-aligned bypass |
| PUNISH (逆鱗) | On/off | Drives the harmonic stage 12 dB harder and trims the added color back |
| QUALITY | Eco, Normal, High | Oversampling tier. All tiers report the same latency: 51 samples at 48 kHz |

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The bundles are written to `build/YinYeng_artefacts/Release/` and are not
installed automatically. Local builds target the host architecture. Pass
`-DYINYENG_UNIVERSAL_BUILD=ON` to build a Universal 2 (arm64 + x86_64) artifact.

The VST3 manifest step fails when the checkout path contains a shell
metacharacter such as `&`. Build through a clean path, e.g.
`ln -s <repo> /tmp/yinyeng-src && cmake -S /tmp/yinyeng-src -B /tmp/yinyeng-rel`.

To render the editor at each supported size and state:

```bash
./build/YinYengUIShot uishots
```

To compare the editor render against `Tests/golden/`, run `tools/ui-golden.sh build`.
Font rasterisation varies across machines, so golden checks stay outside CTest and CI.
After an intentional UI change, refresh the baselines with `./build/YinYengUIShot Tests/golden`,
inspect the updated PNGs, and commit them.

See [`ARCHITECTURE.md`](ARCHITECTURE.md) for the signal flow and module layout.

## Validation

Checked on 2026-12-27 with a local arm64 Release build:

- CTest: 14 of 14 tests in the default build, including the editor layout contract; with `-DYINYENG_DSP_RUST=ON` the Rust parity test is added and all 15 of 15 pass
- `pluginval` strictness 10: VST3 and AU
- `auval`: AU

The AU checks ran on a copy of the bundle registered under a temporary subtype,
so that an older installed build was not tested by mistake.
Loading in a DAW and listening to this build were not part of these checks.
Dated engineering notes are in [`TEST_REPORT.md`](TEST_REPORT.md) and
[`docs/validation/`](docs/validation/).

## Rust port (in progress)

`rust/` ports `Source/DSP` to Rust one module at a time (done: `LevelMatcher`,
`JilesAthertonTape`, `YangCompressor`). The plugin does not use it yet.
`-DYINYENG_DSP_RUST=ON` (needs cargo) builds the `yinyeng-dsp-ffi` staticlib and adds
`YinYengRustParityTests`, which checks the C ABI against the C++ classes bit for bit,
outputs and every state field. Rust never fuses multiply-adds, so the test compiles its
own copy of the C++ sources with `-ffp-contract=off`; the shipped `YinYengDSP` keeps
clang's default. For `JilesAthertonTape` that default differs from the port by under
-132 dBFS on synthetic programme, tone and burst input, but by up to -34 dBFS on a
sign-alternating half-wave (see the test header).
Use Ninja: with the default Unix Makefiles generator the parity test was seen linking
the previous Rust staticlib after a fast rebuild (likely make 3.81's 1 s timestamps).

```bash
cargo test --manifest-path rust/Cargo.toml
cargo clippy --manifest-path rust/Cargo.toml --all-targets -- -D warnings
cmake -S . -B build-rust -G Ninja -DCMAKE_BUILD_TYPE=Release -DYINYENG_DSP_RUST=ON
cmake --build build-rust --parallel && ctest --test-dir build-rust --output-on-failure
```

## License

YinYeng is licensed under the GNU Affero General Public License v3.0 (AGPLv3);
see [LICENSE](LICENSE). JUCE 8 is used under AGPLv3. See
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for third-party notices.

## Known limitations

- Local builds are ad-hoc signed only: no Apple Developer ID, no notarization.
- macOS 11 is the declared minimum. The checks above ran on macOS 15 only.
- The Windows build is untested. The UI fonts are bundled; characters outside
  the bundled Shippori Mincho subset use a system fallback font.
- AAX is not included.
