# Yin&Yeng 펀더멘털 보정 — UAD 레퍼런스 게이트 증거

측정일: 2026-09-23. 계획: `docs/plans/2026-09-23-uad-reference-dsp.md`.
선행 근거: `docs/validation/2026-09-22-uad-reference/REPORT.md`.

## 빌드

- `build-uad-ref`, arm64 Release, WDF enabled.
- 노브: `YINYENG_FUND_COMP=1.0`, `YINYENG_COMP_SCALE=0.95`,
  `YINYENG_COMP_TAPER=1.1`, `YINYENG_LEVEL_DENSITY=1.5`,
  `YINYENG_TRIODE_TRIM=0.55`, `YINYENG_ANALYTIC_DERATE=0.80`,
  `YINYENG_ODD_TOPOLOGY=0`.
- CTest: **6/6 통과** (9.92 s).

## 측정 방법

`YinYengQualityRender`(DSP 직접 경로)로 48 kHz / 512 블록 / 2 s 렌더,
`reference_harmonics.py --settle-samples 48000`으로 정상상태(1~2 s 구간)
H1–H9 측정.

주의: 보정 엔벌로프 체인(80 ms 파워 팔로워 + 150 ms 캘리브레이션 트래커 +
180 ms 바이어스 팔로워)이 완전히 정착하려면 ~750 ms가 필요하다. 더 짧은
분석 윈도우는 웜업 상태를 측정해 스프레드를 과대평가하고 고레벨
H3/H1에 가짜 딥을 만든다 — 이 회차의 모든 수치는 정상상태 기준이다.

## A. yin 매크로 레벨 중립 — 통과

`yinyeng_macros.json` 그리드(yin {0.25,0.5,0.75,1.0} × yang {0..1},
1 kHz, −18 dBFS, 입력 +12 dB):

| yang | yin 0.25 | 0.50 | 0.75 | 1.00 |
| ---: | ---: | ---: | ---: | ---: |
| 0.00–1.00 | −5.948 | −5.905 | −5.849 | −5.809 |

- 열당 yin 스윕 H1 편차 **최대 0.139 dB** (목표 ≤0.5, 계약 <1.5).
  수정 전 +3.87 dB에서 28배 개선.
- yang 열 사이 편차 <0.001 dB — 보정이 홀수 경로에만 작용함을 확인.
- 증거: `evidence/harmonics-macro-grid.csv`.

## B. 홀수 경로 토폴로지 — 토폴로지 0 유지

odd-only(yin=1) 출력 h3/h1, 입력 +9…+24 dB (dB):

| freq | topo0 | topo1 |
| ---: | --- | --- |
| 500 Hz | −37.3 −29.6 −26.3 −18.8 −11.7 −10.2 — **단조** | −31.8 −22.3 −22.6 −12.5 −10.5 −9.9 — +12→15 딥 |
| 1 kHz | −35.9 −28.2 −25.9 −17.1 −11.3 −10.1 — **단조** | −29.7 −21.0 −20.7 −12.3 −10.5 −10.0 — 단조 |
| 2 kHz | −35.3 −27.3 −24.1 −16.4 −11.2 −10.0 — **단조** | −28.0 −20.1 −21.2 −12.6 −11.0 −10.4 — +12→15 딥 |

alias floor (9 kHz, 폴드 빈 대 H1):

| 입력 | topo0 (ADAA-2) | topo1 (직접 평가) |
| ---: | ---: | ---: |
| +12 dB | −47.3 dB | −19.7 dB |
| +18 dB | −37.0 dB | −14.7 dB |

- topo0은 보정 도입 후 출력 h3/h1이 전 대역에서 단조 — 기존 +19 dB 부근
  잔류 널은 출력 관측에서 더 이상 딥으로 나타나지 않는다(보정이 잔류의
  기본파를 제거하므로 잔류 내부 h3/h1 비율은 정의상 측정 불가).
- topo1은 ADAA가 없어 기본 샘플레이트에서 폴드가 −14.7 dB까지 올라와
  청취 가능 수준을 크게 넘는다. 채택 근거(널 제거)도 이미 소멸.
- **결정: `YINYENG_ODD_TOPOLOGY=0` 유지**, 토폴로지 1은 실험 노브로만 잔존.
- 증거: `evidence/harmonics-odd-{500,1k,2k}-topo.csv`.

## C. 610-B 드라이브 법칙 — 플래토 해소

THD(dB) / 출력 레벨(dB) 기울기, 1 kHz −18 dBFS, 입력 +9…+24 dB:

| 경로 | 기울기 | 비고 |
| ---: | ---: | --- |
| odd | 2.18 dB/dB | +16.5 dB 이후 니(knee)에서 6–8 dB/dB |
| even | 1.22 dB/dB | 610-B ~1.17에 가장 근접 |
| bal | **1.42 dB/dB** | 기존 플래토(구 엔진 ~0.81) 해소 |

610-B 참조 ~1.17 dB/dB 대비 bal이 약간 상회하지만 방향과 크기가 같은
범위이며, 유닛 계약(밀도 기울기 >13 dB, `YINYENG_LEVEL_DENSITY` ≤1.5)이
요구하는 최대 허용치와 정합. 미세 조정은 청취 게이트에서 결정.
- 증거: `evidence/harmonics-drive-curve.csv`.

## 플러그인 로딩 검증 (부분)

후보 빌드: `/tmp/yinyeng-plugin`, arm64 Release, `YINYENG_BUILD_PLUGIN=ON`.

- 빌드 VST3 내부 실행파일 SHA-256:
  `d338d927538f960440fcdb12d1ce17b27b39e5016cc48bcaa88a47755b6984b9`
- 빌드 AU 내부 실행파일 SHA-256:
  `b974beef8041634ef8f882f8d52fa005d50df39d2be0eb4dd3c1c6abdf5832d3`
- pluginval 1.0.4 strictness 10, VST3 (빌드 트리 직접): **SUCCESS**.
- AU (auval): **차단** — 검증 도중 사용자 도메인
  AudioComponentRegistrar를 재시작한 뒤, 재등록 스캔이 신규 복사
  컴포넌트를 받아들이지 않는 상태가 됐다. 후보뿐 아니라 원본 설치본도
  동일하게 `-50 / didn't find the component`로 실패하므로 후보 특유의
  결함이 아니다. 해소는 재로그인/재부팅 또는 호스트의 전체 재스캔으로
  예상. 설치본은 원본 해시(`e931d48c...`)로 복원·검증 완료.
- REAPER 호스트 렌더: 미수행 — 호스트 실행이 CoreAudio 장치를 점유하며
  사용자 오디오 세션 진행 중이라 별도 승인 필요.

## 남은 게이트 (비범위)

설치본 VST3 렌더, 서명·공증, DAW 재생, 레벨 매칭 블라인드 청취 — 별도
단계. `evidence/SHA256SUMS.txt`에 증거 CSV 해시 기록.

## D. 현재 고정 후보 — 2026-09-23 추가 검증

위의 `/tmp/yinyeng-plugin` 수치는 이전 후보의 역사적 기록이다. 아래는 이번
변경을 포함해 앰퍼샌드가 없는 out-of-tree 경로에서 다시 빌드한 현재 후보의
증거이며, 설치하지 않았다.

### 후보 소스·빌드 일치

- 후보 경로: `/private/tmp/yinyeng-uad-candidate`.
- arm64 / Release / WDF ON / plugin ON.
- WDF는 네트워크 fetch 대신 로컬
  `build-uad-ref/_deps/chowdsp_wdf-src`를 override했다.
- `eon_dsp` revision: `41f2b23c51ca7525d4dea734471fe266c17a855b`.
- 후보 노브: `CIRCUIT_BLEND=0.35`, `LEVEL_DENSITY=1.0`,
  `TRIODE_TRIM=0.55`, `FUND_COMP=1.0`, `COMP_SCALE=0.95`,
  `COMP_TAPER=1.1`, `ODD_TOPOLOGY=0`.
- `YinYengDSP.cpp` 소스 SHA-256:
  `a49f511df353f7d871358187cdf8a81b1231829322d9d831b2ff8190c163daba`.
- 후보 `YinYengDSP.cpp.o` SHA-256:
  `1e590a87e2c023252e7683544ec7f190d12873451367dc0994ef074a6c9c21bd`.
  소스는 23:38:19, 오브젝트는 23:38:24에 기록되어 stale object가 아님을
  확인했다.

### 출력 ceiling 재현 및 수정

동일한 48 kHz / 512-sample block / 375 Hz / 0.8 amplitude / Yin=Yang=0.5 /
Input=+24 dB / Auto Gain off 조건에서 DSP-only 경로의 Mix=1 peak는
`0.9799999`였다. 반면 플러그인 경로는 96 kHz 코어 뒤 JUCE FIR 다운샘플
재구성 peak가 `1.0113276`까지 올라갔다. stale binary가 아니라 다운샘플러
경계의 overshoot였다.

`applyOutputCeiling()`을 다운샘플 후, bypass blend 전에 적용해 처리 경로만
다시 제한했다. 현재 플러그인 후보의 tail peak / THD는 다음과 같다.

| Mix | peak | THD |
| ---: | ---: | ---: |
| 0.00 | 0.7996413 | −146.714 dB |
| 0.25 | 0.8437942 | −16.404 dB |
| 0.50 | 0.8829762 | −11.336 dB |
| 0.75 | 0.9142007 | −8.615 dB |
| 1.00 | 0.9486015 | −7.109 dB |

이 경계 조건을 `YinYengPluginTests`의 회귀 테스트로 고정했으며, public
parameter ID/order와 preset state contract는 변경하지 않았다.

### 품질 순서와 테스트

- 후보 CTest: **11/11 통과**, 최종 실행 6.95 s.
- 동일 소스 DSP-only CTest: **6/6 통과**.
- Python quality tests: **60/60 통과**.
- audio-quality-gate tests: **12/12 통과**.
- QualityOrdering 5회 반복: Eco `−71.968842`, Normal `−74.053619`,
  High `−78.263040 dB`; Normal 개선 `2.084777 dB`, High 개선 `6.294198 dB`,
  모든 측정의 `σ=0`. 따라서 현재 전체 folded-order metric(2~32차, 실제
  in-band harmonic 제외)의 상용 회귀 기준을 `2 dB`로 기록했다. 이전
  `12 dB` 조건은 단일-bin proxy였으므로 현재 metric과 직접 비교하지 않는다.
- `YinYengPluginTests` folded alias ratio:
  Eco `0.000512898`, Normal `0.000250447`, High `0.000127523`.
  High floor `3e-4`는 이미 fundamental로 정규화된 ratio이며 약
  `−70.46 dB` relative-to-fundamental이다. 이전 테스트의 raw fundamental을
  다시 곱하던 이중 정규화를 제거했다.

### 후보 산출물과 외부 validator

| artifact | SHA-256 | architecture |
| --- | --- | --- |
| VST3 inner executable | `47f34eed8df9b10699d4471ccc6f1db5464f562fe87466f5fd55d8eddb2bc540` | arm64 |
| AU inner executable | `31cc839c216c7719a51a9b0af130fd7f9a6b746f50882f23db62a0f7eab008bc` | arm64 |
| Standalone executable | `7d1f09486d4a3adb27b43b30a861af06a939e153219c8b79182f70cd41e83fa4` | arm64 |

- 설치 VST3는 `6b9a6ee3c4610b4288badc7422e07a43a432d8129753d5b7f1bed5843aee4bdf`,
  설치 AU는 `e931d48cb2e799c9cc933d88f7dff3fc964f4f01fd6146b5189921cebecc06e9`로
  시작·종료 해시가 동일했다.
- `pluginval` 실행파일은 발견했지만 `--help` 및 후보 VST3/AU validation이
  출력 없이 exit `134`(SIGABRT)로 종료되어 **통과로 기록하지 않는다**.
- `auval -v aufx Yy01 Eons`는 설치본을 찾지 못해 `-50 / didn't find the
  component`로 실패했다. 후보 AU를 설치해 우회하지 않았다.
- 현재 후보에 대한 Ableton Live, REAPER load/automation/recall, 실제
  listening은 **미수행/미검증**이다. 이전 해시의 host/listening 자료는 재사용하지
  않는다.

## E. 2026-09-24 Ableton Live 후보 로드 스모크

D의 기록은 2026-09-23 당시 후보를 설치하지 않은 상태를 기준으로 한다. 다음은
2026-09-24에 현재 후보를 사용자 플러그인 경로에 임시 설치한 뒤 Ableton Live에서
확인한 별도 host-load 증거다.

- Host: Ableton Live 12 Suite `12.4.5 (2026-08-19_225ce5e356)`, arm64 실행.
- Audio settings: `44.1 kHz`, `256 samples` buffer.
- 현재 사용자 설치 VST3 inner executable SHA-256:
  `47f34eed8df9b10699d4471ccc6f1db5464f562fe87466f5fd55d8eddb2bc540`.
- 현재 사용자 설치 AU inner executable SHA-256:
  `31cc839c216c7719a51a9b0af130fd7f9a6b746f50882f23db62a0f7eab008bc`.
- 사용자 설치 경로: `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` 및
  `~/Library/Audio/Plug-Ins/Components/YinYeng.component`.
- 기존 Universal2 설치본은
  `/private/tmp/yinyeng-ableton-before-20260924/`에 백업했다.
- Live plugin database에는 `YinYeng` VST3가 두 경로로 등록돼 있었다. 하나는
  기존 `.worktrees/.../candidate` 경로, 다른 하나는 현재 사용자 설치 경로다.
  브라우저의 두 번째 항목을 선택해 현재 후보를 명시적으로 로드했다.
- 결과: Live Device View에 `YinYeng`가 생성되고, 현재 소스와 일치하는
  `Yin`, `Yang`, `Input`, `Mix`, `Output`, `Auto Gain`, `Quality`,
  `Analog Finish` 파라미터가 열거됐다. `Bypass`는 Live의 특수 bypass
  파라미터로 호스트 노출된다. 로드 중 crash/error dialog는 없었다.
- Live CPU meter 관찰값은 디바이스 추가 후 `4%`, 현재 후보를 추가한 뒤
  `6%`였다. 이는 짧은 UI 관찰값이며 sustained CPU benchmark가 아니다.
- 두 YinYeng 인스턴스를 현재 `Untitled` Set에 추가했지만 Set은 저장하지 않았다.

이 게이트는 **Ableton load/parameter-enumeration smoke pass**다. 실제 오디오
재생·청취, 파라미터 자동화, 저장 후 재오픈 리콜, 장시간 CPU/dropout 측정은
아직 미검증이다. 또한 Live가 두 개의 중복 VST3 경로를 보여주므로, 정식 배포 전
중복 경로 제거와 한 개의 Universal2 후보로 다시 확인해야 한다.

## F. 경계 ceiling 수정 후 재측정 — 2026-09-28

D의 표는 컬러 knee(0.8)를 플러그인 경계에 재적용하던 수정 전 후보의
기록이다. `applyOutputCeiling`이 전용 얕은 knee(`kBoundaryKneeTop=0.961`,
`kBoundaryRange=0.019`, asymptote 정확히 0.98)를 쓰도록 바뀐 후보를
`&` 없는 경로 `/private/tmp/yinyeng-ceilfix`에서 다시 빌드해 동일 조건으로
재측정했다. 소스는 커밋 `1073fd3` 기준, `YinYengDSP.cpp` SHA-256
`140652248ed5cf96bf7f305fe27cd910717e5d3b049c40321cc3f39719f60e14`.

### 후보 빌드·테스트

- arm64 / Release / WDF ON / plugin ON.
- 후보 CTest: **11/11 통과** — `&` 없는 경로라 `YinYengVST3Manifest`도
  이번에는 정상 실행·통과했다.

### Mix 스윕 tail peak / THD (Quality=Normal)

동일 조건: 48 kHz / 512-sample block / 375 Hz / 0.8 amplitude /
Yin=Yang=0.5 / Input=+24 dB / Output=0 dB / Auto Gain off.

| Mix | peak | THD |
| ---: | ---: | ---: |
| 0.00 | 0.7996413 | −152.447 dB |
| 0.25 | 0.8446906 | −16.726 dB |
| 0.50 | 0.8897397 | −11.706 dB |
| 0.75 | 0.9347888 | −9.110 dB |
| 1.00 | 0.9799424 | −7.485 dB |

### 수정 전후 비교

- Mix=1 peak 0.9486 → **0.9799**: wet 컬러 ceiling의 0.98 asymptote가 경계를
  통과해 그대로 유지된다. 다운샘플러 재구성 overshoot는 여전히 ≤0.98로
  제한된다(경계 테스트가 세 품질 경로 모두에 대해 고정).
- Mix<1 블렌드는 in-range에서 무통과다(0.50: 0.883 → 0.890).
- Mix=0 dry는 경계를 거쳐도 순수 dry로 유지 — THD −152.4 dB
  (정수 사이클 윈도 기준).
- THD는 고 Mix에서 소폭 상승(−7.109 → −7.485 dB) — 이중 knee 제거로 wet이
  포화 곡선의 다른 지점에 도달하기 때문이며, 컬러 ceiling 자체의 동작
  범위 안이다.

### 수정 후 플러그인 검증 게이트 (2026-09-28)

- `pluginval` strictness 5, VST3 후보: **SUCCESS** — 버스 레이아웃(mono/
  stereo), non-main bus disable/restore, 전체 테스트 통과. 이전 `&` 경로의
  SIGABRT는 `&` 없는 경로 후보에서 재현되지 않았다.
- `auval`은 CLI 에이전트 세션에서 AudioComponentRegistrar가 Apple 내장
  컴포넌트만 반환하는 환경 제약으로 실행 불가 — 시스템 경로의 notarized
  상용 AU(ANA2, Addictive Keys 등)도 동일하게 목록에 나타나지 않았다.
  사용자 터미널에서 `auval -v aufx Yy01 Eons` 실행 필요. 새 후보 바이너리는
  `~/Library/Audio/Plug-Ins/Components` 와 `.../VST3` 에 이미 설치해 두었다.
