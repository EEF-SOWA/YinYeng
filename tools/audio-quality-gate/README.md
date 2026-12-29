# Audio Quality Gate

`aqg` is a framework-neutral offline quality runner for audio DSP projects.
The package owns configuration, analysis, gates, and reports; each product owns
a process adapter that renders its DSP through JSON + IEEE float32 WAV.

This directory is intentionally standalone and does not import YinYeng code.
It can be moved into its own repository without changing the Python package.

## Development use

```sh
PYTHONPATH=tools/audio-quality-gate/src \
  python3 -m aqg --version

PYTHONPATH=tools/audio-quality-gate/src \
  python3 -m unittest discover -s tools/audio-quality-gate/tests -v
```

## Project use

```sh
aqg doctor --config quality/aqg.toml --build-dir /tmp/product-build
aqg plan --config quality/aqg.toml --suite core --build-dir /tmp/product-build
aqg run --config quality/aqg.toml --suite core \
  --build-dir /tmp/product-build --report-dir /tmp/product-aqg-report
```

Use a new report directory for each run. Existing directories are rejected.

`report.json` is canonical. `report.md` and `junit.xml` are generated from it.
An automated pass does not imply plugin validator, host loading, UI, or listening evidence.

## Global/offline executable

The package has no runtime dependencies. A single executable archive can be built with the
Python standard library, including on machines where a fresh virtual environment has no package
build backend installed:

```sh
python3 tools/audio-quality-gate/build_zipapp.py --output /tmp/aqg
/tmp/aqg --version
```

Move that generated `aqg` file into a directory already on `PATH` when installing outside a
restricted workspace. Normal `pipx`/`uv tool` installation remains available when the declared
build backend can be installed.
