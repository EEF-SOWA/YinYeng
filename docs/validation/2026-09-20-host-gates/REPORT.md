# YinYeng host validation — 2026-09-21

## Candidate identity

- Source checkout: `main` at `5dc8fd6`
- Fresh build directory: `/private/tmp/yinyeng-ableton-gate-20260921`
- VST3 executable SHA256: `10cdb9f5cdf7620336de067609f9566f654b229ee0ee030711c32d4430ecaa59`
- AU executable SHA256: `f34fe5216b9eb79f102ea76adf6bb6b905017044a04d2c76dba7e3cdfd4e8c1a`
- The installed VST3 and AU executable hashes matched these candidate hashes during validation.

## Automated gates

- Fresh Release CTest: **PASS**, 9/9 tests.
- pluginval 1.0.4, strictness 10, VST3: **PASS**.
- pluginval 1.0.4, strictness 10, installed AU: **PASS**. It emitted a non-failing current-program `-1` warning.
- `auval -v aufx Yy01 Eons`: **PASS**.
- Covered by the host validators: 44.1, 48 and 96 kHz in pluginval; up to 192 kHz in auval; block sizes 64–1024 in pluginval and 64–4096 in auval; state, automation and fuzz checks.

## Ableton Live 12.4.5

- Result: **PASS** for current-binary load, parameter write, and saved-set state.
- Host: Live 12.4.5, 48.0 kHz, 256-sample buffer, Audient iD14.
- Audio settings reported 8.58 ms input latency, 8.35 ms output latency, and 16.9 ms overall latency.
- With system VST3 enabled and the old custom VST3 folder disabled, Live's browser found `YinYeng` and loaded the installed candidate whose executable hash is the VST3 hash above.
- The host device panel exposed all nine parameters, including `Analog Finish`; changing it to On produced `Value: On` in Live's accessibility state.
- The current-binary set was saved at `/private/tmp/yinyeng-ableton-gate-20260921/YinYeng-CurrentBinary-Recall Project/YinYeng-CurrentBinary-Recall Project/YinYeng-CurrentBinary-Recall.als` (21,337 bytes). The saved set remained open with the device and `Analog Finish=On` visible.
- Observed idle Performance Impact Meter: 3%. This is not a stress, playback, or sustained-CPU measurement.
- A prior Live 12.4.5 rescan/open sequence produced a local crash report at `/Users/sungha/Library/Application Support/Ableton/Live Reports/Ableton Crash Report 2026-09-21 231105 Live 12.4.5.zip`. The report shows Live's main thread faulting in `CreateDeviceUnitsListMember` during `OnSessionDidReceiveFocus` while handling an Apple Event open-URLs request (`EXC_BAD_ACCESS` at `0x38`). After Live restarted, the one-window browser load above succeeded. This is recorded as a Live window/rescan incident; it is not evidence that YinYeng's DSP crashed Live.
- Fresh current-binary reload after the crash was not used as a claim; the evidence above is the successful load and saved-set state in the restarted Live session.

## Scope decision

- Ableton Live is the supported DAW gate for this validation.
- REAPER is intentionally out of scope; no REAPER load, render, or compatibility claim is made.

## Proof boundary

These results establish fresh build/tests, pluginval/auval validation, and Ableton load/parameter/state-save evidence for the hashed candidate. They do not establish listening quality, Ableton audio-render equivalence, recorded automation, sustained CPU performance, or REAPER compatibility.
