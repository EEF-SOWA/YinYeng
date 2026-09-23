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
