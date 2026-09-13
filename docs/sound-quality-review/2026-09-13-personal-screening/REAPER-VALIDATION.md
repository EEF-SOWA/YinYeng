# REAPER validation — round 2 candidate (2026-09-14)

Installed app: /Applications/REAPER.app
Version read from Info.plist: 7.79.0_06dd787u

Candidate DSP commit: bf54360e2ab789c2a3a16be9a9f97f9c34da5445
Candidate VST3 executable SHA-256:
369f88f6c1851e35a21e2b85301f80fd372a806684cd0859f449dc09f09e2a18
Installed VST3 (untouched reference): executable SHA-256
51a019a5ee2c20279a99cccfef532959f94c66c951ed7317b760aab3ebfd7d5c

## pluginval (completed 2026-09-13 22:03 KST)

Tool: pluginval 1.0.4 (built against JUCE 8.0.3; candidate uses JUCE 8.0.4 —
version mismatch recorded, not hidden).
Settings: strictness 10, seed 9132026, 44.1/48/96 kHz, block sizes 64–1024,
90 s per-test timeout.
Target: Distribution/personal-review-2026-09-13-r2/candidate/YinYeng.vst3
(the same bundle as the executable hashed above).
Outcome: SUCCESS — cold/warm open, editor, editor-while-processing, audio
processing, non-releasing processing, state save/restore, automation,
parameter fuzz, bus layout all completed without failure.
Evidence: reaper/out/host-validation-2026-09-13/pluginval/
(full report txt + console.log, kept untracked under the gitignored reaper/out
tree). SHA-256: console.log
ea6e0db22e244dbf7765f8f2b3545648b39a03fe507ccf71ba77634e1cd4b3bb;
report txt
03255d826ae4e618f50294871ffe07e44e2e57b92af7b1b2885b588aab7c1f89.

pluginval exercises the plug-in in a headless JUCE host. It is NOT a REAPER
load, NOT audio playback, and NOT a listening test.

## REAPER isolated smoke (INCOMPLETE)

Setup prepared and verified: disposable profile at
/tmp/yinyeng-host-20260913 (reaper.ini vstpath pointing at profile VST dir
containing only the candidate bundle), four-trial controller smoke scripts
committed under reaper/out/host-validation-2026-09-13/controller-smoke/.

Run 1 (2026-09-13 ~22:00, PTY session): isolated instance scanned the system
VST3 set (reaper-vstplugins_arm64.ini grew 543 to 1259+ lines) but the smoke
never started; the PTY session ended and the instance exited with it.
Run 2 (2026-09-14 07:41, PTY session 53735): instance PID 24818 restarted
with the same profile; scan finished but no host-smoke-1.txt appeared, and
Computer Use reported the Mac locked (operator away from the machine), so any
blocking dialog could not be observed or dismissed. No host run is claimed.

- Development scan / actual VST3 load: NOT VERIFIED
- Playback / parameter automation / bypass / quality switching: NOT RUN
- 44.1/48/96 kHz real-time in host: NOT RUN
- Project save / close / reopen with candidate: NOT RUN
- Baseline-relative host CPU / dropouts: NOT RUN
- Final-binary UI inspection in host: NOT RUN

The isolated profile proves the scan imported the candidate from the profile
VST path (YinYeng.vst3 entry present, profile path untouched installed copy);
that is scan-level evidence only, not load or playback evidence.

## Remaining gates

Ableton Live 12 Suite validation: NOT RUN (app not launched this round).
12-trial blind listening: operator-only; votes.tsv remains empty and
candidate_adopted stays false. If any gate changes the final binary, repeat
this record with the new hash.
