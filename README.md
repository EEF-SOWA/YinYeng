# YinYeng

YinYeng is a JUCE audio effect that blends program-dependent odd and even
harmonic colour through two primary macros. The full-band dry signal remains
intact while protected nonlinear paths add the harmonic residual.

## Current product surface

- Yin odd-harmonic and Yang even-harmonic macros
- Input, parallel mix, output, Auto Gain and bypass controls
- Eco, Normal and High oversampling modes
- 24 factory presets plus state-backed user presets
- KILN PAPER, YIN YANG, CRYO MAGMA and LACQUER editor skins
- VST3, Audio Unit and Standalone macOS targets

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Local builds target the host architecture. Pass
-DYINYENG_UNIVERSAL_BUILD=ON to build a Universal 2 (arm64 + x86_64) artifact.
WDF-based Yang circuit colour is enabled by default.

The VST3 manifest step fails when the checkout path contains a shell
metacharacter such as `&` (CMake emits the bundle path unquoted). Build
release artefacts through a clean path, e.g.
`ln -s <repo> /tmp/yinyeng-src && cmake -S /tmp/yinyeng-src -B /tmp/yinyeng-rel`.

### Rust port (in progress)

`rust/` ports `Source/DSP` to Rust one module at a time (done: `LevelMatcher`,
`OddOrderShaper`, `JilesAthertonTape`, `YangCompressor`). The plugin does not use it yet.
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

## Evidence

- [`TEST_REPORT.md`](TEST_REPORT.md): dated engineering verification notes
- [`docs/sound-quality-review/2026-09-06-tuned/REPORT.md`](docs/sound-quality-review/2026-09-06-tuned/REPORT.md): latest objective sound review
- [`docs/sound-quality-review/2026-09-06-tuned/BEFORE-AFTER.md`](docs/sound-quality-review/2026-09-06-tuned/BEFORE-AFTER.md): high-frequency refinement comparison
- [`docs/ui-skins/2026-09-06/`](docs/ui-skins/2026-09-06/): current editor render set

Automated DSP, build and render evidence does not by itself prove DAW loading,
subjective listening quality, Developer ID signing or notarization. Those gates
must be recorded separately before a release claim.

## Third-party software

See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
