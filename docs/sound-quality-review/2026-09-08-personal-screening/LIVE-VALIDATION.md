# Ableton Live validation — BLOCKED

Installed app: /Applications/Ableton Live 12 Suite.app
Version read from Info.plist: 12.4.5 (2026-08-19_225ce5e356)

Candidate DSP commit: 50cfd36ea53dbff29d4609951bd0224415ff088f
Candidate VST3 executable SHA-256:
4e5ea325e0dcd44db960d050a42d6b62246a768abf093b0180db25d78d2498ab

Computer Use reported the Mac locked. No completed host run is claimed.

- Development scan / actual VST3 load: NOT RUN
- Playback / parameter automation / bypass / quality switching: NOT RUN
- 44.1/48/96 kHz, actual buffers and host PDC: NOT RUN
- Presets, project save / close / reopen: NOT RUN
- Warmed baseline-relative host CPU / dropouts: NOT RUN
- Final-binary UI inspection: NOT RUN

Use a disposable project and scoped development scan. Baseline and candidate
have the same plug-in identity: select only one test bundle per isolated scan.
Do not interpret CTest, offline WAVs, or another host's result as these checks.
If UI integration changes the final binary, repeat this gate with its new hash.
