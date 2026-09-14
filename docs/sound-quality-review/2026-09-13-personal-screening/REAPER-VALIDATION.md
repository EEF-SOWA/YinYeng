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

## REAPER isolated smoke (COMPLETED 2026-09-14 17:20-17:22 KST)

Setup prepared and verified: disposable profile at
/tmp/yinyeng-host-20260913 (reaper.ini vstpath pointing at profile VST dir
containing only the candidate bundle), four-trial controller smoke scripts
committed under reaper/out/host-validation-2026-09-13/controller-smoke/.

Run 1 (2026-09-13 ~22:00) and run 2 (2026-09-14 07:41) were blocked: the Mac
locked with the operator away, so a first-run audio-device prompt could not
be dismissed. Run 3 (2026-09-14 17:18, after remote unlock via Tailscale +
VNC) loaded the same disposable profile; the audio-device dialog was
dismissed with "No" through accessibility (PID 93226) and the phase-1
controller smoke ran to completion.

### Phase 1 (add trial / A-B compare / persist handlers)

host-smoke-1.txt: tracks=8, max_unmuted=1, after_close_unmuted=0,
status=done. Key sequence 97, 98, 51, 110, 112, 101, 113, 116, -1 all
handled; A/B overlap assertion never fired. votes.tsv gained 2 entries
(t01=A conf 2, t02=tie) with the disposable automated note marker.

### Phase 2 (close trial / export handlers)

host-smoke-2.txt: tracks=8, max_unmuted=1, after_close_unmuted=0,
status=done. Key sequence 97, 98, 50, 119, 116, -1 all handled; two more
votes recorded (t03=B, t04=tie), closing the four-trial disposable pack.

### Load-path evidence

reaper-vstplugins_arm64.ini inside the isolated profile lists only the
profile-path candidate bundle (YinYeng.vst3 and the temporary scan copy);
the installed system copy was not referenced. The candidate ran under the
isolated REAPER instance for the duration of both phases.

These runs prove real-host load, real-time key-driven controller handling,
track/mute state integrity across close, and automated vote capture. They do
NOT prove listening quality (votes are scripted), CPU headroom, sample-rate
sweep, or project save/reopen persistence.

- Actual VST3 load in host: VERIFIED (isolated profile, candidate-only path)
- Key-driven controller handlers (add/A-B/persist/close/export): VERIFIED
- Track mute-state integrity across close: VERIFIED (0 leaked unmuted)
- Automated vote capture (4 disposable votes): VERIFIED
- Playback with audible output: scripted/disposable only, no listening claim
- 44.1/48/96 kHz real-time sweep in host: NOT RUN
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
