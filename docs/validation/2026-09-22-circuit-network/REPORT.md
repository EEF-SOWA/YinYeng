# YinYeng 회로 모델 개선 검증 — 2026-09-22

## 후보 식별

- 소스 커밋: `e2a08e9` (`feat(dsp): add stateful circuit network around yang core`)
- Release 빌드: `/private/tmp/yinyeng-ableton-gate-20260921`
- 설치 VST3 실행 파일 SHA256: `8c80bf0fb1c258d5b472a673a59766a0c28cba0b33f0abc8b5fc72a4a7ecc07c`
- 설치 AU 실행 파일 SHA256: `c71be517611ae4b0c80ddb7acf49795edfcadbf199be078fa1e6d6c1ca965606`
- 설치본 경로: `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3`, `~/Library/Audio/Plug-Ins/Components/YinYeng.component`

## 회로 모델 1차 패스

이번 단계는 기존 YANG WDF diode core와 공개 YIN/YANG even-symmetry 계약을 유지한 채, `HarmonicEngine`의 샘플 단위 상태 경로를 추가했다.

- coupling capacitor equivalent: 12 Hz high-pass state
- grid-charge memory: 1.5 ms attack, 140 ms release, threshold 0.12, depth 0.24
- plate/load pole: 16 kHz one-pole state before transformer-density term
- 새 상태는 `AnalogEvenStage`의 양/음 probe 안에서 이중 진행하지 않고 샘플당 한 번 갱신한다.

이는 UAD 회로와의 동등성을 입증하는 단계가 아니다. 실제 authorised reference capture 또는 하드웨어 측정값에 대한 계수 보정은 다음 단계로 남아 있다. 현재 WDF 토폴로지는 여전히 단일 diode core이며, full multi-node triode/plate/transformer cascade는 구현하지 않았다.

## 자동 검증

- Release CTest: **PASS**, 9/9.
- AQG core: **PASS**. canonical report: `/private/tmp/yinyeng-aqg-circuit-network-20260922-final/report.md`.
- AQG 측정: digital silence 0, non-finite containment true, output peak 0.97923028, YIN odd dominance 11.653544, YANG even dominance 308.67622, transient attack peak ratio 0.99222884.
- pluginval 1.0.4 strictness 10, fresh VST3: **PASS**.
- pluginval 1.0.4 strictness 10, installed AU: **PASS**. non-failing current-program `-1` warning만 보고됨.
- `auval -v aufx Yy01 Eons`: **PASS**.

## 오프라인 sound-review

- 산출물: `/private/tmp/yinyeng-circuit-network-review-20260922-final/`
- renderer: `/private/tmp/yinyeng-ableton-gate-20260921/YinYengQualityRender`
- 대표 folded-harmonic 최악값: Eco -79.70 dB, Normal -91.72 dB, High -86.71 dB.
- 60 Hz + 7 kHz IMD 최악값: -37.23 dB. 18/19 kHz pair: -44.64 dB.
- Auto Gain off sweep peak: 1.02.
- 이 결과는 deterministic offline processor 경로 측정이며, UAD와의 직접 일치 또는 사람의 청취 선호를 증명하지 않는다. AQG, host load, listening은 별도 게이트다.

## Ableton Live 게이트

- Host: Ableton Live 12.4.5
- Audio: Audient iD14, 48.0 kHz, 256 samples
- Latency: input 8.58 ms, output 8.35 ms, overall 16.9 ms
- 현재 설치본 VST3를 Live 브라우저에서 찾아 실제 `YinYeng` device로 로드: **PASS**.
- Device panel에서 9개 파라미터가 표시됨: Mix, Yin, Yang, Input, Quality, Bypass, Output, Analog Finish, Auto Gain.
- `Analog Finish`를 On으로 변경한 뒤 Live accessibility state에서 `Value: On` 확인: **PASS**.
- 관찰 시 Performance Impact Meter: 13%. 이는 현재 세트의 순간 미터이며, 장시간 CPU/dropout 시험이나 렌더 증거가 아니다.
- 기존 검증 세트의 저장되지 않은 변경사항은 보존했으므로, 이번 후보에 대한 save/reopen recall은 아직 주장하지 않는다.

## 범위와 증명 경계

- Ableton Live를 이 저장소의 지원 DAW 게이트로 사용한다.
- REAPER는 요청에 따라 더 이상 사용하지 않으며, 이 후보에 대해 REAPER load/render/compatibility 주장을 하지 않는다.
- 통과한 게이트는 이 커밋과 위 SHA256에 묶인 자동 검증, AU/VST3 validator, Ableton 현재 바이너리 로드/파라미터 입력이다.
- 미검증: UAD 직접 A/B, authorised hardware/reference capture 보정, Ableton playback/render/listening, sustained CPU/dropout, save/reopen recall, signing/notarization.
