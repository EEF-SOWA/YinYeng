# YinYeng 회로 모델 개선 검증 — 2026-09-22

## 후보 식별

- 소스 커밋: `e500457` (`feat(dsp): move yang coupling and load into wdf topology`)
- Release 빌드: `/private/tmp/yinyeng-ableton-gate-20260921`
- 설치 VST3 실행 파일 SHA256: `cc3e208fe9a7921d19d4a6c2282f527f42e3556fcd7e0756907316996020775c`
- 설치 AU 실행 파일 SHA256: `96df44642bc60a316558cd63b02466eb1e483ebc5bd3f08b15579689cc5741b4`
- 설치본 경로: `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3`, `~/Library/Audio/Plug-Ins/Components/YinYeng.component`

## 회로 모델 2차 패스

이번 단계는 기존 YANG WDF diode core의 앞뒤를 실제 WDF 노드로 연결했다. 공개 YIN/YANG even-symmetry 계약과 `HarmonicEngine`의 샘플 단위 상태 경로는 유지한다.

- source branch: 4.7 kΩ resistive source → 10 µF series coupling capacitor
- nonlinear node: diode root with the existing polarity inverter
- plate/load shunt: 220 kΩ ∥ 220 pF `ResistorCapacitorParallelT`
- 상태 네트워크는 `ResistorCapacitorSeriesT`와 `ResistorCapacitorParallelT`가 샘플레이트에 맞춰 prepare/reset된다.
- WDF capacitor history를 양·음 probe에서 두 번 진행할 수 없으므로 `abs(input)`을 한 번만 넣어 회로 상태를 샘플당 한 번 갱신한다. 이 방식으로 `f(x)=f(-x)` 계약을 유지한다.

이는 UAD 회로와의 동등성을 입증하는 단계가 아니다. 실제 authorised reference capture 또는 하드웨어 측정값에 대한 계수 보정은 다음 단계로 남아 있다. triode의 full multi-node conduction과 transformer hysteresis까지 포함한 모델은 아직 구현하지 않았다.

## 자동 검증

- Release CTest: **PASS**, 9/9.
- AQG core: **PASS**. canonical report: `/private/tmp/yinyeng-aqg-wdf-network-20260922/report.md`.
- AQG 측정: digital silence 0, non-finite containment true, output peak 0.97923368, YIN odd dominance 11.653544, YANG even dominance 284.86391, transient attack peak ratio 0.99214976.
- stereo tolerance spread 누적값은 `0.0559601`이었고 finite/bounded/even-symmetry 검사를 통과했다. 이전 pole-only 단계보다 커진 값이므로 reference capture와 청취 게이트에서 확인할 회귀 후보로 남긴다.
- pluginval 1.0.4 strictness 10, fresh Release VST3: **PASS**.
- pluginval 1.0.4 strictness 10, installed VST3: **PASS**.
- `auval -v aufx Yy01 Eons`: **PASS**.

## 오프라인 sound-review

- 산출물: `/private/tmp/yinyeng-wdf-network-review-20260922/`
- renderer: `/private/tmp/yinyeng-ableton-gate-20260921/YinYengQualityRender`
- 대표 folded-harmonic 최악값: Eco -71.51 dB, Normal -91.72 dB, High -86.71 dB.
- 60 Hz + 7 kHz IMD 최악값: -37.23 dB. 18/19 kHz pair: -44.59 dB.
- Auto Gain off sweep peak: 1.02.
- 이 결과는 deterministic offline processor 경로 측정이며, UAD와의 직접 일치 또는 사람의 청취 선호를 증명하지 않는다. AQG, host load, listening은 별도 게이트다.

## Ableton Live 게이트

- Host: Ableton Live 12.4.5
- Audio: Audient iD14, 48.0 kHz, 256 samples
- Latency: input 8.58 ms, output 8.35 ms, overall 16.9 ms
- 현재 설치본 VST3를 Live 브라우저에서 새 오디오 트랙에 실제 `YinYeng` device로 로드: **PASS**.
- Live PID 91671의 실행 이미지 매핑에서 새 VST3 경로를 확인: `/Users/sungha/Library/Audio/Plug-Ins/VST3/YinYeng.vst3/Contents/MacOS/YinYeng`.
- Device panel에서 9개 파라미터가 표시됨: Mix, Yin, Yang, Input, Quality, Bypass, Output, Analog Finish, Auto Gain.
- 새 장치의 기본 상태에서 `Analog Finish=On`과 9개 파라미터가 Live accessibility state에 표시됨: **PASS**.
- 관찰 시 Performance Impact Meter: 12–14%. 이는 현재 세트의 순간 미터이며, 장시간 CPU/dropout 시험이나 렌더 증거가 아니다.
- 기존 검증 세트의 저장되지 않은 변경사항은 보존했으므로, 이번 후보에 대한 save/reopen recall은 아직 주장하지 않는다.

## 범위와 증명 경계

- Ableton Live를 이 저장소의 지원 DAW 게이트로 사용한다.
- REAPER는 요청에 따라 더 이상 사용하지 않으며, 이 후보에 대해 REAPER load/render/compatibility 주장을 하지 않는다.
- 통과한 게이트는 이 커밋과 위 SHA256에 묶인 자동 검증, AU/VST3 validator, Ableton 현재 VST3 바이너리 로드/파라미터 표시다.
- 미검증: UAD 직접 A/B, authorised hardware/reference capture 보정, Ableton playback/render/listening, sustained CPU/dropout, save/reopen recall, signing/notarization.
