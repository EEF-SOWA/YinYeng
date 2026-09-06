# REAPER DSP lab: Task 6 delivery and remaining host gate

Branch: codex/reaper-dsp-lab. Parent at start: 7def551f6a9dffd5ee9d3ef11cb615897391e433.

## Delivered

- Reproducible anonymous PCM packs, balanced randomized A/B side allocation,
  private seed/mapping and sample-preserving WAV metadata stripping.
- REAPER controller with A/B, stop, next/previous, vote, confidence, note,
  hidden tracks and append-only vote persistence.
- Exact 12-trial scoring: >=8 preferences, <=1 confidence-3 regression,
  explicit objective evidence required. Reject duplicate/incomplete votes,
  changed audio, changed public metadata, and changed votes after reveal.
- CLI listening-project and score-preferences, and shell-quoted script launch.
- Python suite: 44/44 pass. git diff --check: pass.
- Preserved earlier uncommitted profile staging and render-template fixes.
  Stored the render driver under reaper/Scripts/EON; it now refuses stale
  output and reports file presence rather than inferring success from idle
  transport.

## Evidence boundaries

The earlier lab-smoke.wav exists: 48 kHz, stereo, 24-bit integer PCM, 8 seconds,
2,304,000 audio bytes. SHA-256:

    7e932e3c9835f431fbdaaa113416b40a62eb67b33006c5112b075ef930a000d3

Its old status file remained at status=tracks. These container checks do not
prove its audible DSP behavior or validate the newly parameterized render
driver. That driver still needs a fresh run.

Actual Task 6 host validation was attempted using the cached isolated profile.
REAPER waited in Init_Audio -> MessageBox -> NSRunAlertPanel. Computer Use
reported the Mac locked. The disposable controller had not executed: no
host-smoke log or listening.rpp was created. Therefore Lua execution,
actual A/B switching, button clicks, project reopen and DAW listening are
NOT passed. Installed binary strings contain the selected REAPER API names,
but that is only API-name evidence, not successful execution.

No production DSP constants changed, no candidate was promoted, and no
subjective votes were collected. The builder checks supplied RMS/LU deltas
and PCM dimensions; independent LUFS and alignment verification remain
operator requirements in LISTENING_PROTOCOL.md.

## Resume without rediscovery

Work from this worktree. Keep the cached profile:

    /tmp/yinyeng-reaper-lab-fresh/profile

The generated disposable four-trial pack is:

    reaper/out/listening/disposable-host-01

All sides contain the same prior probe render. It cannot qualify a candidate.
After unlocking the Mac, refresh the two scripts before launching:

    cp reaper/Scripts/EON/yinyeng_blind_ab.lua reaper/out/listening/disposable-host-01/listen.lua
    cp quality/tests/blind_host_smoke.lua reaper/out/listening/disposable-host-01/host_smoke.lua
    YY_SMOKE_PHASE=1 /Applications/REAPER.app/Contents/MacOS/REAPER -newinst -nosplash -cfgfile /tmp/yinyeng-reaper-lab-fresh/profile/reaper.ini "$PWD/reaper/out/listening/disposable-host-01/host_smoke.lua"

Use a PTY. Dismiss the audio-device dialog with No and, if shown, the normal
evaluation dialog with Still Evaluating. Do not alter the license/profile cache.
The test driver mutes the master and drives the real key handlers. Expected
phase 1: 8 tracks, max_unmuted=1, after_close_unmuted=0, two stored votes.

Close the owned test instance; reopen the saved listening.rpp with the same
profile and run host_smoke.lua with YY_SMOKE_PHASE=2 in its process environment.
Expected: four total unique votes, a closed marker, and the same mute limits.
This is automated handler validation; additionally check actual buttons in
the controller with a fresh disposable pack. Real musical preference requires
the user's twelve-trial listening run after candidate rendering/objective gates.

Do not retry -renderproject: the known usable route is API-composed Lua with
the cached profile. Do not kill unrelated REAPER instances or delete the cache.
