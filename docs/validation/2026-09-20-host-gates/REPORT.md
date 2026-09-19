# YinYeng host validation — 2026-09-20

## Candidate identity

- Source checkout: `main` at `b5e6144`
- Fresh build directory: `/private/tmp/yinyeng-fresh-gate`
- VST3 executable SHA256: `c10e6dfd05005990aa811410af56e8415efe52447baa9ebcb6c0a2a7539d7fb7`
- AU executable SHA256: `9e22cec9aa6b5b0e266916e6ae508ae402b5d9b06f31d1d8833e874790177fdc`
- The installed VST3 and AU executable hashes matched these candidate hashes during validation.

## Automated gates

- Fresh Release CTest: **PASS**, 9/9 tests.
- pluginval 1.0.4, strictness 10, VST3: **PASS**.
- pluginval 1.0.4, strictness 10, installed AU: **PASS**. It emitted a non-failing current-program `-1` warning.
- `auval -v aufx Yy01 Eons`: **PASS**.
- Covered by the host validators: 44.1, 48 and 96 kHz in pluginval; up to 192 kHz in auval; block sizes 64–1024 in pluginval and 64–4096 in auval; state, automation and fuzz checks.

## Ableton Live 12.4.5

- Result: **PASS** for current-binary load and state recall.
- Host sample rate: 48.0 kHz.
- Temporarily enabled the VST3 system folders and disabled the existing custom VST3 folder, rescanned, and loaded a new YinYeng instance from the installed candidate.
- The host parameter panel exposed all nine parameters, including `Analog Finish`.
- Set `Analog Finish` to On, saved the Set, switched to a new Set, and reopened the saved Set.
- After reopen, YinYeng loaded and `Analog Finish` recalled as On (`Value: 1`, `Details: On`).
- Observed idle Performance Impact Meter: 3–4%. This is not a stress or playback CPU measurement.
- Recall fixture: `/private/tmp/yinyeng-live-validation-20260920/YinYeng-Recall Project/YinYeng-Recall.als` (24,665 bytes).
- Restored Live's original plug-in folder preferences after validation: VST3 system folders Off; custom VST3 folder On.

## REAPER

- Result: **BLOCKED**, with no current-binary load or render claim.
- REAPER's profile chooser intercepted the attempted isolated `-cfgfile` run. A second scripted launch did not keep the intended environment variables, and the temporary script path entered an unproductive file-dialog/high-CPU state.
- The validation process was stopped and the temporary script registration was removed from the existing `eonqc-final` profile. No user project was modified.
- Remaining gate: run the current VST3 from a long-lived foreground terminal with a truly isolated profile, then prove load, state recall and a bounded render.

## Proof boundary

These results establish fresh build/tests, pluginval/auval validation, and Ableton load/state recall for the hashed candidate. They do not establish listening quality, audio render equivalence, sustained CPU performance, or REAPER compatibility.
