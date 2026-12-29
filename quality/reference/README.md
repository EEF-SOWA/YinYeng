# Reference comparison renders

Yin&Yeng's sound-quality work needs an external yardstick. These manifests
render the installed UAD reference plug-ins and Yin&Yeng through the same
soundcraft contract (48 kHz, stereo, 512-sample blocks, a -18 dBFS 1 kHz sine)
so their measured colour can be compared on identical input.

## Manifests

    manifests/uaudio_610a_drive.json     610-A Input=Hi, Level sweep
    manifests/uaudio_610b_drive.json     610-B Gain sweep
    manifests/uaudio_la2a_drive.json     LA-2A with Peak Reduction off and on
    manifests/uaudio_1176_drive.json     1176 Input sweep at 4:1
    manifests/uaudio_610a_100hz.json     610-A drive sweep at 100 Hz
    manifests/uaudio_610b_100hz.json     610-B drive sweep at 100 Hz
    manifests/yinyeng_drive.json         Yin&Yeng balanced input sweep
    manifests/yinyeng_knee.json          Yin&Yeng finer input sweep around the knee
    manifests/yinyeng_knee_100hz.json    Yin&Yeng knee sweep at 100 Hz
    manifests/yinyeng_knee_500hz.json    Yin&Yeng knee sweep at 500 Hz
    manifests/yinyeng_macros.json        Yin&Yeng yin x yang macro grid at +12 dB
    manifests/yinyeng_engine_curve.json  Yin&Yeng engine density curve

`yinyeng_engine_curve.json` points at the installed bundle and uses a -18 dB
output trim to keep the output ceiling out of the measurement. That only works
once the gain-staging change is installed; against the older installed build the
ceiling sits before the output trim, so the top of the sweep is ceiling-limited
and cannot be read as engine behaviour.

## Rendering

    soundcraft run quality/reference/manifests/uaudio_610b_drive.json \
        --out /tmp/610b.json

Each run writes its WAVs to a directory under the soundcraft runs root. That
root is git-ignored, so copy anything needed as evidence into
`docs/validation/`.

## Parameter indices

soundcraft addresses plug-in parameters by VST3 index, not by name. UAD exposes
its parameters with IDs "48", "49", ... in index order, so the host index is the
UAD parameter ID minus 48. The ID-to-control names come from
`<bundle>/Contents/Resources/manifest.json`, which UA ships inside the bundle.

| Device | index -> control |
| --- | --- |
| 610-A | 0 Input select, 2 Input gain, 3 Polarity, 4 Lo Gain, 5 Hi Gain, 6 Level, 7 Output |
| 610-B | 0 Input select, 2 Gain, 3 Polarity, 4 Lo Freq, 5 Lo Gain, 6 Hi Freq, 7 Hi Gain, 8 Level, 9 Output |
| Pultec EQP-1A | 0 Low Freq, 1 Low Boost, 2 Low Cut, 3 Hi Freq, 4 Hi Boost, 5 Hi Q, 6 Hi Cut Freq, 7 Hi Cut, 8 EQ In, 9 Level |
| LA-2A | 0 Peak Reduction, 1 Gain, 2 Ratio |
| 1176 | 0 Input, 1 Output, 2 Attack, 3 Release, 4 Ratio |

To re-derive the index map for an unknown plug-in, declare a deliberately wrong
`parameter_ids` entry: the host refuses the render and prints the plug-in's
hosted parameter IDs in the error text.

## Analysis

    PYTHONPATH=quality python3 quality/reference_harmonics.py \
        --label 610-B=/path/to/runs/uaudio-610-b-... \
        --label YinYeng=/path/to/runs/yinyeng-... \
        --frequency-hz 1000 \
        --output /tmp/reference-harmonics.csv

The script reports the coherent H1-H9 spectrum of the settled part of each
render, relative harmonic levels, and an FFT-based THD. Compare devices at
matched output level; the harness prints a spectrum, not a listening verdict.
