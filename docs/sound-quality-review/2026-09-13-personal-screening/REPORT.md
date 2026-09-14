# YinYeng 개인용 DSP 2차 스크리닝

2026-09-13. 유망 후보를 보존했으며 최종 채택은 하지 않았다.

## 결과와 변경 범위

12 kHz 배음 경로를 유지하고 `kDrivePerMacro`만 1.25 → 1.0으로 낮췄다.
실제 drive는 `1 + kDrivePerMacro * macro`이므로 macro=1에서 2.25 → 2.0이다.
음/양 다항식 비율, WDF 혼합, 잔차 게인, 출력 trim, 공개 파라미터 ID는 그대로다.
상수 변경이므로 새 처리 단계, 할당, 잠금을 추가하지 않았다. `cpp-pro` 스킬의
상수 표현·실행 환경 검증 원칙을 적용했다. 음질 우위를 의미하는 것은 아니다.

- 기준: 1차 12 kHz 후보 `50cfd36ea53dbff29d4609951bd0224415ff088f`.
- 새 후보: `bf54360e2ab789c2a3a16be9a9f97f9c34da5445`.
- 기준 tone/IMD/AQG는 **9월 8일 보존 결과 재사용**. 바이너리 해시와 소스를 대조했다.
- 새 후보 테스트·음악 렌더, 양쪽 배음 상세·원음 임펄스·DC·시간 비교는 **9월 13일 실행**.
- 원본 main, 일상 사용 설치본, 다른 워크트리와 `.continuity/`는 변경하지 않았다.

## 측정값

48 kHz, 기존 216개 tone / 18개 IMD 조합의 선택 지표 최악값이다.
alias는 선택된 folded-harmonic bin 측정이며 전체 가청 대역 alias 에너지나 청취 점수가 아니다.
IMD는 지정된 18/19 kHz 두 톤의 측정값이다. dB 값은 낮을수록 작다.

| 지표 | 기존 12 kHz | 새 drive 1.0 후보 | 변화 |
|---|---:|---:|---:|
| Eco alias | -58.43 dB | -63.96 dB | -5.53 dB |
| Normal alias | -86.36 dB | -89.57 dB | -3.21 dB |
| High alias | -96.61 dB | -97.33 dB | -0.71 dB |
| Eco IMD | -32.52 dB | -34.70 dB | -2.18 dB |
| Normal IMD | -33.38 dB | -35.65 dB | -2.27 dB |
| High IMD | -33.54 dB | -35.84 dB | -2.30 dB |
| 출력 sample peak, Auto Gain OFF | 1.218115 | 1.164094 | 감소 |

Peak는 여전히 1.0을 넘는다. 이 플러그인은 limiter가 아니며 출력 headroom은 필요하다.

## 배음 질감의 비용

새 `quality/harmonic_detail.py`는 실제 C++ 렌더러에 375/1000 Hz, 입력 0.1/0.4/0.8,
Yin-only/Yang-only macro=1, High 조건을 넣어 H1~H9를 측정한다.
49,152 샘플 중 앞 24,576개를 버리고 정수 주기 FFT로 분석했다. 별도 단위 검사 2개를 추가했다.
절대 bin 크기가 측정 바닥에 가까운 값의 상대 변화는 성능 근거로 사용하지 않는다.

1000 Hz / 입력 0.4 예:

- Yin H3 -2.20 dB, H5 -4.42 dB: H5/H3 비율은 약 2.22 dB 감소.
- Yang H2 -1.72 dB, H4 -3.85 dB: H4/H2 비율은 약 2.13 dB 감소.
- 낮은 입력 0.1에서는 H3가 약 3 dB, H2가 약 2 dB 작아진다.
- 높은 입력 0.8 / 1000 Hz에서는 H3가 0.28 dB 증가한다. 모든 배음이 일률적으로 줄지는 않는다.

따라서 거칠음 감소를 기대할 수 있는 **청취 후보**지만, 원하는 배음 밀도도 약해질 수 있다.
주관적 우열은 미확정이며 low-order colour 보존이라고 주장하지 않는다.

## 탈락시킨 첫 실험

같은 라운드에서 먼저 고차 다항식 계수를 0.25 → 0.10으로 줄였다.
CTest 9/9 및 수치 한계는 통과했지만 Eco alias가 -58.43 → -56.64 dB로 악화됐다.
375 Hz / 입력 0.4에서 Yang H4 +2.50 dB, Yin H5 +0.84 dB였다.
앞단 tanh를 거치므로 다항식 차수/계수와 실제 배음 크기는 동일하지 않다.
이 실험은 방향 부합성이 부족해 탈락시켰고 소스·바이너리·측정값을
`Distribution/personal-review-2026-09-13-r2/rejected-high-order-010/`에 보존했다.
2차 라운드에서 2개 후보를 시험했으며 추가 탐색보다 호스트/청취 판정이 다음 단계다.

## 검증과 경계

- 후보 Release arm64, JUCE 8.0.4, WDF ON, 실제 PluginProcessor 렌더 경로.
- 후보 AQG core 및 CTest **9/9** 통과. Python **53/53** 통과. 기존 테스트·한계 변경 없음.
- 양쪽 원음 임펄스 44.1/48/96 kHz × Eco/Normal/High: 샘플 단위 동일.
- 파형 peak 지연 Eco 65, Normal/High 64 샘플: 이것을 host-reported latency라고 부르지 않는다.
- 정착 후 생성 잔차 DC 평균 2.5034e-6 → 2.6226e-6: 소폭 증가도 기록했다.
- 10초 stereo offline 렌더 중앙 시간 변화 Eco -0.25%, Normal -0.30%, High -0.20%.
  실행/I/O 포함이며 표본 3회라 CPU 개선 주장에 사용하지 않는다. 실제 DAW CPU 미검증.
- 네 곡 × 세 설정, High 모드 **12쌍**, 검출 lag 모두 0, 최소 상관 0.999902.
- RMS 차이 최대 3.66e-9 dB, integrated loudness 차이 최대 **0.03 LU**.
- 네 소스는 전체 곡 발췌이며 단독 보컬/드럼/악기 스템 범위는 아직 없다.
- 투표 0회. REAPER의 VST3 로드·자동화·재개·PDC·CPU와 양쪽 모니터링 청취는 미완료.
  Ableton Live는 후보 VST3 로드/UI, Automation Arm 입력 경로, bypass 토글,
  저장 후 재오픈 시 디바이스·Yin Curve 복원, 빈 세트 CPU 3%까지 확인했다.
  실제 재생 중 자동화 레인, PDC, 장시간 CPU/드롭아웃, 청취 판정은 미완료다.
- 두 VST3 ad-hoc 서명 검증 통과. 공인 notarization, pluginval, DAW 로드 증거는 아니다.
- 이번 턴에는 Mac 잠금을 재확인하지 않았다. 과거 잠금을 현재 상태로 단정하지 않는다.

## 전달물과 재현

폴더: `Distribution/personal-review-2026-09-13-r2/` (git 제외, 로컬 보존).

- `YinYeng-experimental-drive100-arm64.zip`: 후보 VST3, README, BUILD, 내부 SHA256.
  SHA256 `aec3467ed8f890b5233da3cd9349a6ae85a1fc6abe9209754495c502fde8595f`.
- `YinYeng-listening-preview.zip`: 익명 WAV 24개, 응답 양식, SHA256, private key 제외.
  SHA256 `9e6f46ea38dabe0ec06247ec8ccd6552c1c5d9aaed7be516e61341e28b29cf31`.
- 두 ZIP의 CRC 및 내용 해시 검증, 보존 파일 209개 해시 검증 완료.
- `BUILD.json`, `SHA256.json`, `comparison.json`, `harmonic-detail.csv`, 각 후보 AQG/CSV/소스.
- 익명 대응표는 `reaper/out/personal-preview-2026-09-13-r2/listening/private/`에만 보관.
- `candidate/CMakeCache.txt`, `flags.make`, 빌드 로그로 환경을 보존했다.
- 빌드 경로 `/tmp/yinyeng-quality-r2.dmmHZ3/build`는 임시다. 납품 바이너리는 위 Distribution에 복사했다.
- `freeze_delivery.py`는 신규 ZIP 생성을 포함하므로 같은 폴더 재실행 시 덮어쓰기를 거부한다.

기존 계획의 최종 채택 조건(두 호스트 검증 + 유효 청취 12회 중 후보 선호 8회 이상 등)은 유지한다.
다음은 남은 REAPER/Live 실호스트 검사와 청취다. 현재 설치본은 해시
`51a019a5ee2c20279a99cccfef532959f94c66c951ed7317b760aab3ebfd7d5c` 그대로다.
