# Yin & Yeng test report

## 2026-10-24 — alias 주파수 스캔 추가 (측정 도구)

공식 alias 게이트는 probe 주파수의 **단일 bin**만 보고 harmonic_limit이 32다. yin 계열 보이싱의
alias 바닥은 입력 주파수에 따라 크게 흔들리는데, 이 조합은 그 흔들림을 구조적으로 볼 수 없다.
이번 회차는 그 흔들림을 재는 **report-only** 스캔 도구를 추가했다. DSP·파라미터·프리셋·음색과
`quality/aqg.toml` 임계값은 변경하지 않았고, 기본 코어 스위트도 그대로다.

### 변경 (`quality/alias_scan.py`, `quality/tests/test_alias_scan.py`)

- `alias_scan.py` (티어 E) — 4-term Blackman-Harris 창, harmonic_limit 128, guard ±60 Hz.
  8.5 ~ 11.5 kHz를 0.5 kHz 간격으로, 44100/48000/96000 Hz × Eco/Normal/High ×
  yin-hot(1.0/0.0)·balanced(0.7/0.5) × amp 0.8/0.4 조합에서 측정한다(252행). JSON과 Markdown을 낸다.
- `alias_sum_dbc` — 예측 fold 성분의 에너지 합 `sum(m^2)`을 `H1^2`으로 나눈 dBc.
- `max_spur_dbc` — 하모닉 그리드 밖 최대 단일 성분. 짝수 산물이 있는 balanced 행은 이 값으로 읽는다.
- 제안 임계값 `PROPOSED_THRESHOLD_DBC = -50.7` — **강제 아님**, 품질 툴링 오너 승인 대상.
- 테스트 31개 추가·수정. 그중 `test_sum_uses_magnitude_squared_not_magnitude`는 알려진
  −40 dBc 스퍼를 **절대 레벨**로 검사해 분모 규약(magnitude² vs magnitude) 혼동을 막는다.

### 검증

| 항목 | 명령 | 결과 |
|---|---|---|
| alias 스캔 테스트 | `pytest tests/test_alias_scan.py -q` | 31 passed |
| 품질 전체 스위트 | `pytest tests -q` | 107 passed, 18 subtests passed |
| 주파수 스윕 실행 | `alias_scan.py --renderer /tmp/q-gate/YinYengQualityRender` | 252행 생성 |
| 반복 결정성 (6점 × 3회) | 동일 렌더 3회 | 산포 0.00 dB |
| 창 오프셋 민감도 (±4096 샘플, 5점) | 워밍업 기준 오프셋 이동 | alias_sum 산포 0.18 ~ 0.71 dB |
| oracle 대조 (27점) | `alias_truth.analyse`와 에너지 비교 | 불일치 0건 (0.01 dB 이내) |

측정 최악점: yin-hot / amp 0.8 / **11 kHz / 44100 Hz / Normal = −48.71 dBc**(max_spur −51.85 @10600 Hz).
제안 임계값 −50.7 dBc 기준 위반 2건. 전체 252행 중앙값 −68.71 dBc.
보이싱·주파수에 따라 같은 티어에서 스윙이 13.8 ~ 19.7 dB다.

oracle(`/tmp/yinyeng-bins/alias_truth.py`)의 공개값이 이 스캔보다 깨끗하게 읽히는 이유를 확인했다.
oracle은 에너지 합(크기 제곱)을 `h1`으로 나누는데, 분모가 `h1**2`이어야 한다. oracle 계산값을
올바른 분모로 재계산하면 27개 지점 전부에서 이 스캔과 일치한다. 자세한 대조는
[docs/validation/2026-10-24-alias-frequency-scan/REPORT.md](docs/validation/2026-10-24-alias-frequency-scan/REPORT.md).

### 미수행

- `quality/aqg.toml` 임계값 변경 — 오너 승인 대상이며 이번 범위 밖.
- CTest 12개 재실행 — DSP 코드 변경 없음.
- pluginval / auval — 플러그인 바이너리 변경 없음.
- 192 kHz 및 yang-only 렌더 — 지정 범위 밖.
- A/B 청취 판정 — 별도 청취 게이트.

## 2026-10-23 — yin-hot 최악값 게이트 추가 (측정 도구)

`quality_order.py`는 6케이스 **중앙값**만 판정했다. 중앙값은 작업 범위의 가운데를 답하지만 제품의 바닥은 답하지 않는다.
같은 실행에서 yin-hot이 중앙값보다 16 dB 낮으므로, 중앙값 전용 게이트는 바닥이 무너져도 볼 수 없다.
`TOP-TIER-SOUND-PROGRAM.md` T3는 최악값을 별도 기준으로 규정했고, 이번 회차에 그 기준을 게이트로 만들었다.
DSP·파라미터·프리셋·음색은 변경하지 않았다.

### 변경 (`quality/quality_order.py`)

`measure_quality_cases()`가 (케이스, 티어) 18행을 그대로 돌려주고, 중앙값과 최악값은 같은 행에서 서로 다른 통계로 계산된다. 재측정 없이 두 통계가 어긋나지 않을 수 없다.

- `assert_yin_hot_floor()` — 레이트별 회귀 바. 위반은 하드 실패.
- `yin_hot_target_met()` — T3 타깃(−60 dB). 기본 advisory, `--enforce-target`에서 강제.
- `format_report()` — 중앙값과 최악값을 **별도 절**로 출력한다. 같은 표에 섞지 않는 규칙(§6)을 출력 형식에서 강제한다.
- `--json` 추가. 실패해도 수치를 먼저 출력한 뒤 게이트를 판정한다.

### 레이트별 회귀 바 — 공유 바는 성립하지 않는다

yin-hot 바닥은 레이트가 오르면 중앙값과 **반대 방향**으로 움직인다.

| 호스트 레이트 | Eco | Normal | High | 최악값 | 회귀 바 |
|---:|---:|---:|---:|---:|---:|
| 44 100 | −57.16 | −57.16 | −62.79 | −57.16 | −56.1 |
| 48 000 | −57.29 | −57.27 | −59.92 | −57.27 | −56.2 |
| 96 000 | −55.01 | −55.61 | −54.10 | −54.10 | −53.0 |
| 192 000 | −61.44 | −61.44 | −61.44 | −61.44 | −60.4 |

48 kHz 공유 바를 96 kHz에 적용하면 96 kHz가 거짓 실패하고, 96 kHz 바를 48 kHz에 적용하면 48 kHz 회귀를 놓친다. 192 kHz는 티어가 수렴하며(알려진 계약) 이 케이스에서는 T3 타깃까지 통과한다.

### 검증

| 항목 | 결과 |
|---|---|
| `quality/tests/test_quality_order.py` | **19/19 통과** (기존 3 + 신규 16) |
| 음성 대조 — yin-hot 1.5 dB 악화 (4개 레이트 각각) | 전부 `ValueError` 검출 |
| 음성 대조 — 전 티어 동반 붕괴(−52 dB) | 검출 (중앙값 게이트가 놓치는 형태) |
| 음성 대조 — 티어 누락 | 검출 |
| 음성 대조 — High가 Normal보다 악화 | 검출 |
| 렌더러 게이트 44.1/48/96/192 kHz | 4개 레이트 전부 exit 0 |
| `ctest` | **11/12 통과**. `YinYengVST3Manifest`는 알려진 `&` 경로 문제 |

`YinYengQualityOrdering96k`를 CTest에 추가했다. 96 kHz는 yin-hot이 48 kHz보다 악화되는 레이트이므로 48 kHz 전용 실행으로는 볼 수 없다.

테스트는 임계값 숫자가 아니라 **의미**를 검증한다. 초기 초안이 `normal > eco - 2.0` (원본 `MIN_NORMAL_IMPROVEMENT_DB`)을 `normal > eco + 1.0`으로 옮기며 부호를 뒤집었고, 테스트는 통과하는데 게이트는 아무것도 잡지 못했다. 그 회귀를 음성 대조로 잡아 `require_normal_improvement` 플래그로 두 계약을 분리했다.

### 미수행

DAW 로드, CPU 소크, 블라인드 청취. 이번 회차는 측정 도구만 다루었으며 음색 판정이 아니다. T3는 여전히 열려 있다(Eco/Normal −57 dB, 96 kHz High −54 dB).

## 2026-10-23 — 코드 리뷰 표준 + 호스트 레이트 alias 재검증

리뷰 메커니즘을 문서로 고정하고(`CODE_REVIEW.md`, PR 템플릿, CODEOWNERS),
그 과정에서 품질 게이트의 측정 결함 1건과 계약 공백 1건을 확인했다.
DSP 보이싱과 공개 파라미터는 바뀌지 않았다.

### 측정 도구 수정 (`quality/quality_order.py`)

`analyse_alias`는 창함수 없는 단일 빈 DFT를 쓰므로 분석 구간이 기본파의
정수 주기여야 한다. 고정 16384/4096 윈도우는 48 kHz에서만 우연히 정수
주기(2560)였고, 44.1 kHz에서는 2786.395 주기가 되어 기본파 누설이 폴드
성분으로 계산된다.

| 윈도우 | Eco | Normal | High | 6케이스 분산 |
|---|---:|---:|---:|---|
| 고정 16384/4096 | −50.24 | −50.24 | −50.38 | 거의 없음 (전부 −50.2…−50.4) |
| 정수 주기 (본문 11 025) | −70.35 | −70.35 | −72.98 | −56.1 … −91.1 |

수정: `analysis_window()` 추가(본문을 기본파 주기의 정수배로 내림 정렬),
`--sample-rate` 인자 추가. 임계값은 변경하지 않았다.
**48 kHz 출력은 수정 전후 동일**(−72.61 / −72.60 / −75.97).

### 재측정 결과

| 호스트 레이트 | Eco | Normal | High |
|---:|---:|---:|---:|
| 44 100 | −70.35 | −70.35 | −72.98 |
| 48 000 | −72.61 | −72.60 | −75.97 |
| 96 000 | −76.17 | −76.27 | −79.40 |
| 192 000 | −75.18 | −75.18 | −75.18 |

핸드오프의 "96 kHz −56.0/−56.3/−57.9"는 **재현되지 않는다**. 그 값은 최악값
대역이고 48 kHz 값은 중앙값이었다. 같은 표에서 두 통계량을 섞어 고레이트
열화라는 없는 추세가 만들어졌다. alias는 레이트가 오르면 개선된다.

실제 최악은 `yin-hot`(yin=1, yang=0, 진폭 0.8)이며 레이트와 무관하게
−53.5…−56.5 dB다. High 티어는 이 케이스에서 44.1/48 kHz 4–6 dB, 96 kHz 0.4 dB
개선한다.

### 확인된 계약 공백 — 192 kHz에서 Normal과 High가 동일

동일 입력(1 kHz, 진폭 0.4, yin=yang=1) 렌더 SHA-256:

```
192 kHz  Eco     eacdf241…9389c1
192 kHz  Normal  47f8b6e1…c04afe
192 kHz  High    47f8b6e1…c04afe   ← Normal과 바이트 동일
```

`QualityPath::prepare`의 `shift = round(log2(SR/48000))`가 192 kHz에서 2이므로
Eco/Normal/High가 모두 1 스테이지로 수렴한다. 의도된 축소지만 사용자에게
보이는 선택자가 무효라는 점은 문서화되지 않았다. DSP 변경은 사운드 오너
판단이므로 이번 회차에서는 수정하지 않고 `ARCHITECTURE.md` §Oversampling에
명시했다.

### 192 kHz 티어 표기 정정 (Tier C + Tier B)

`activeOversamplingStages()`를 단일 진실 원천으로 추가하고 `QualityPath::prepare`가
이를 호출하게 했다. 에디터는 같은 함수로 136 kHz 이상에서 세 번째 항목을
`HIGH = NORMAL`로 표기하고 툴팁을 바꾼다. DSP·파라미터·프리셋은 변경 없음.

회귀 테스트 `testQualityTierLabelFollowsHostRate()`를 `EditorContractTests`에
추가했다. 수정을 제거한 음성 대조에서
`FAIL: 192 kHz should mark High as identical to Normal`(exit 1)로 실제 검출됨을
확인한 뒤 원복했다.

### yin-hot alias 분해

최악 케이스(yin=1, yang=0, 진폭 0.8, 10 kHz, 48 kHz)의 배음별 기여:

| 티어 | 총합 | H11 | H9 | H5 | H3 |
|---|---:|---:|---:|---:|---:|
| Eco/Normal | −56.47 | −60.77 (37 %) | −60.90 (36 %) | −65.70 (12 %) | −66.69 (10 %) |
| High | −59.86 | −62.45 (55 %) | −64.13 (37 %) | −79.63 (1 %) | −75.32 (3 %) |

에너지의 73–92 %가 H9·H11에 몰려 있고, 스테이지를 늘려도 이 둘은 3.2/1.7 dB만
개선된다. 추가 오버샘플링은 저차 성분만 잡으므로 yin-hot의 해법이 아니다.
상세: [`docs/validation/2026-10-23-yin-hot-alias/REPORT.md`](docs/validation/2026-10-23-yin-hot-alias/REPORT.md)

### yin-hot 원인 분리 (소스 무수정)

기존 CMake 노브만으로 변형을 분리했다. 각 변형마다 `build` 캐시를 재구성하고
렌더러만 재빌드했으며, 종료 후 전 값(0.55 / 0 / 0)을 원복해 기준값 재현을 확인했다.

| 변형 | Eco | High | Eco 변화 |
|---|---:|---:|---:|
| 기준 (ship) | −56.47 | −59.86 | — |
| `TRIODE_TRIM=0` | **−64.24** | **−67.48** | **+7.77 dB** |
| `ODD_TOPOLOGY=1` | −53.45 | −54.46 | −3.02 dB |
| `DRIVE_DENSITY=0.5` | −52.97 | −56.26 | −3.50 dB |

**트라이오드 push-pull residual이 yin-hot 바닥의 원인**이다. 제거만으로 H9·H11이
8 dB 내려간다. 토폴로지·구동 밀도는 원인이 아니며 현재 기본값이 옳다.
트림 하향(0.55→0.35)은 2.3 dB를 얻고 잔차 36 %를 깎는 거래라 권장하지 않는다.

이어서 트라이오드 입력 대역 제한(진단 노브, 8 kHz까지 +2.87 dB)과 트라이오드
단 ADAA-2를 모두 측정했다. 입력 대역 제한은 7.77 dB 중 2.87 dB만 회복해 기각.
ADAA-2는 구현·검증했으나 **총합 +0.26 dB**(Eco)에 그쳤고, 켜면 기음 보상이
어긋나 공개 기음 계약(`testAdaa2LowersInharmonicFloor`)이 깨져 되돌렸다.

원인을 다시 규명했다. 192 kHz 렌더의 FFT에서 6/14 kHz 성분은 **비배음**이며
2k·6k·14k·18k·22k·26k·34k·38k·46k·54k·66k 사다리를 이룬다. 이는 **H17–H45
(170–450 kHz) 고차 배음이 오버샘플링 나이퀴스트에서 폴딩**한 것이다
(H37=370 kHz→14 kHz, H39=390 kHz→6 kHz). 이 폴딩 주파수는 오버샘플링 배수에
불변이라(192 kHz와 384 kHz 모두 H39→6 kHz) 스테이지 추가와 ADAA-2가 거의 듣지
않는다. 메트릭의 "H9→6k" 표기는 오귀속이다 — 오버샘플링 레이트에서 H9(90 kHz)는
나이퀴스트 아래의 실제 배음이고, 6 kHz 빈은 H39의 폴딩이다.
상세: [`docs/validation/2026-10-23-yin-hot-experiments/REPORT.md`](docs/validation/2026-10-23-yin-hot-experiments/REPORT.md)

### 검증

| 항목 | 결과 |
|---|---|
| 48 kHz 게이트 회귀 | 없음 (−72.61 / −72.60 / −75.97, 수정 전후 동일) |
| 44.1 / 96 / 192 kHz 게이트 | 정상 산출 |
| 선형 경로 null 대조 (yin=yang=0) | 44.1 kHz −155.53 / 48 kHz −150.77 / 96 kHz −153.18 dB |
| 렌더러 빌드 | `cmake --build build --target YinYengQualityRender` 통과 |
| 전체 CTest | 10/11 통과 |
| `YinYengVST3Manifest` | **실패 — 기존 환경 문제**. 이 빌드 디렉터리 경로에 `&`가 있어 JUCE 매니페스트 후처리가 깨진다(README §Build and test에 문서화). 이번 변경과 무관하며 `/tmp` 심링크 경로 빌드로 우회한다. |

상세: [`docs/validation/2026-10-23-alias-by-rate/REPORT.md`](docs/validation/2026-10-23-alias-by-rate/REPORT.md)

### 미수행

pluginval, auval, DAW 로드, CPU 소크, 블라인드 청취, `/tmp` 경로에서의
VST3 매니페스트 재확인. 이번 회차는 측정 도구·UI 표기·문서만 다뤘으며
릴리스 게이트 증거가 아니다.

## 2026-10-23 — 4차 Butterworth 드라이브 프리필터 (IMD/에어 파레토)

비선형 드라이브 프리필터를 2차 버터워스 바이쿼드 1개(12 dB/oct)에서
4차 버터워스 극 Q(0.5411961, 1.3065630)를 쓰는 2개 캐스케이드(24 dB/oct)로
바꾸고, 적응 컷오프 상한을 18 kHz에서 16 kHz로 내렸다. 공개 파라미터 ID,
프리셋 인덱스, 할당·잠금·레이턴시·오버샘플링 계약은 바뀌지 않았다.

측정은 기존 게이트와 같은 하네스(YANG=1, mix=1, autoGain off)를 썼다.

| 구성 | 18/19 kHz 차이음 비율 | 12 kHz | 14 kHz | 15 kHz |
|---|---|---|---|---|
| 2차 @18k (기존) | 0.01411 | 0.02042 | 0.02001 | 0.01881 |
| 4차 @18k | 0.01305 | 0.02213 | 0.02249 | 0.02134 |
| 4차 @17k | 0.00920 | 0.02067 | 0.02134 | 0.01961 |
| **4차 @16k (채택)** | **0.00606** | **0.02008** | **0.01961** | **0.01720** |
| 4차 @15k | 0.00377 | 0.02017 | 0.01720 | 0.01424 |

차이음은 -7.34 dB(0.01411 → 0.00606) 줄고 12/14/15 kHz 잔차는 -0.15 dB 이내로
유지된다. 17 kHz는 15 kHz 에어가 2.3 dB 줄어 최종점에서 제외했다. 기존
host-rate 에어 게이트도 48.6x로 통과한다.

- 빌드/검사: `/tmp/yinyeng-gate` Release (경로의 `&` 때문에 README의 심링크
  우회 사용). CTest **11/11 통과**, 임시 진단 출력 제거 후 재검증.
- 플러그인 검증: `pluginval` 1.0.4 strictness 10 VST3 **SUCCESS**,
  `auval` 1.10.0 AU **AU VALIDATION SUCCEEDED**(35 PASS, 임시 설치 후 설치본
  SHA 원복 확인), `aqg run --suite core` **PASSED**.
- 상세: [`docs/sound-quality-review/2026-10-23-drive-lowpass-order/REPORT.md`](docs/sound-quality-review/2026-10-23-drive-lowpass-order/REPORT.md)
- 미수행: DAW 로드, CPU 소크, 블라인드 청취.

## 2026-09-02 — Global Audio Quality Gate MVP

YinYeng 전용 테스트 코드를 복사하지 않고 다른 오디오 프로젝트에서도 재사용할 수 있는
독립 Python package `tools/audio-quality-gate/`와 프로젝트 adapter `quality/`를 추가했다.
AQG core는 YinYeng source를 import하지 않으며 JSON + IEEE float32 WAV process protocol로
제품 DSP와 분리된다. `doctor`, `plan`, `run`, `report` 및 canonical JSON, Markdown, JUnit
출력을 구현했다.

| 검증 | 결과 |
|---|---|
| AQG package unit/E2E | 8/8 통과 |
| 공백 + `&` 프로젝트 경로 E2E | 통과 |
| 의도적 RED threshold | `FAILED` 검출 |
| dependency-free zipapp | `/tmp/aqg-global`, `aqg 0.1.0` 실행 통과 |
| WDF ON AQG core | 13/13 required checks 통과 |
| WDF ON native CTest import | 4/4 통과 |
| WDF OFF AQG core | 13/13 required checks 통과 |
| WDF OFF native CTest import | 4/4 통과 |
| missing renderer taxonomy | `BLOCKED` / overall `INCOMPLETE` 확인 |

WDF ON 주요 metric은 YIN H3/H2 `98.824`, YANG H2/H3 `577.608`, harmonic density
quiet/medium/loud `0.012781/0.047521/0.219694`, transient attack/sustain density ratio
`0.863880`, low/presence residual RMS `0.008095/0.073408`이다. WDF OFF도 같은 gate를
통과했다.

WDF ON fresh configure는 실행 환경의 DNS 차단으로 dependency clone에 실패했다. 기존
검증 cache의 정확한 고정 commit
`43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`를 확인한 뒤 source override로 재현했다.

검증 산출물:

- WDF ON: `/tmp/yinyeng-aqg-on-cached.FhjBWM/final-report/`
- WDF OFF: `/tmp/yinyeng-aqg-off.0ykpKK/final-report/`

미구현/미수행: 별도 글로벌 저장소 추출, FFT alias·latency·performance analyzer,
preset matrix, artifact/서명 검사, pluginval, auval, UI/DAW/청취. AQG core pass는 이
후속 증거를 의미하지 않는다.

## 2026-09-02 — Harmonic Engine V2 Phase 1-3

레벨에 따라 배음 밀도가 뒤집히던 원인을 수정하고, chowdsp_wdf 기반의
even-symmetric 단일 다이오드 residual을 YANG에 25% 혼합했다. 원래 단일 다이오드
출력은 odd 성분도 포함하므로 `(f(x)+f(-x))/2` 투영으로 공개 계약(YANG=짝수)을
보존했다. 외부 dependency는 commit
`43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`에 고정했고 BSD-3-Clause 고지를
`THIRD_PARTY_NOTICES.md`에 추가했다.

또한 raw Chebyshev의 선형항이 중간 레벨 기본음을 상쇄하던 경로를 cubic/quintic
residual로 교체하고, 최대 drive를 7x에서 3.5x로 낮췄다. harmonic density는
입력 amplitude 0.05/0.25/0.80에서 0.0128/0.0475/0.2197로 단조 증가한다.
transient 제어는 fast/slow 차이를 레벨 정규화하고 harmonic input만 최대 87% 보호해
attack/sustain residual density 0.0371/0.0430을 기록했다.

| 검증 | 결과 |
|---|---|
| WDF ON DSP Release CTest | 4/4 통과 |
| WDF OFF fallback DSP Release CTest | 4/4 통과 |
| Universal-2 VST3/AU/Standalone 빌드 | 통과 |
| 산출물 아키텍처 | arm64 + x86_64 확인 |
| VST3 ad-hoc codesign strict verify | 통과 |
| 전체 Release CTest | 8/8 통과 |
| 48/192 kHz transient timing invariance | 통과 |
| WDF digital silence/even symmetry/non-finite containment | 통과 |
| 14 kHz alias probe (Eco/Normal/High) | 1.024e-2 / 2.016e-5 / 9.708e-6 |
| 96-preset core render, WDF ON/OFF | 1.64s / 1.22s real (단일 실행, 약 35% overhead) |

전체 검증 빌드: `/tmp/yinyeng-full-v2.xFg8fk/build`

미수행: 설치, pluginval, auval host discovery, Developer ID 서명/공증, 실제 DAW
로딩 및 A/B 청취. Phase 4 멀티밴드와 Phase 5 triode/neural 제품 통합은 청취 및
reference-data gate 전까지 보류한다. 위 core render 시간은 동일 머신 단일 실행이며
실제 DAW 세션의 CPU 사용률을 뜻하지 않는다.

## 2026-09-01 — 메인 체크아웃 완성 검증

메인 브랜치에 상용 리디자인 구현을 통합하고, 기존 메인 WIP는 `stash@{0}`
(`pre-yinyeng-completion-main-wip`)로 보존했다. 로컬 JUCE 8.0.4와 앰퍼샌드가 없는
임시 소스 심볼릭 링크에서 Release 빌드를 재현했다.

| 검증 | 결과 |
|---|---|
| 코어 클린 빌드 (`YINYENG_BUILD_PLUGIN=OFF`) | 통과 |
| JUCE Release 전체 빌드 (VST3/AU/Standalone) | 통과 |
| 전체 CTest | 8/8 통과 |
| VST3 `moduleinfo.json` 이름/버전/카테고리 검사 | 통과 |
| VST3/AU/Standalone 아키텍처 | Universal 2 (`arm64` + `x86_64`) |
| `codesign --verify --deep --strict` | VST3 통과(ad-hoc), AU/Standalone 미서명 |

재현에 사용한 검증 산출물:

`/tmp/yinyeng-final-main.Cj8nWG/build/YinYeng_artefacts/Release/`

해당 폴더에는 `VST3/YinYeng.vst3`, `AU/YinYeng.component`,
`Standalone/YinYeng.app`이 있으며 VST3 manifest SHA-256은
`6986f95b4c339d907282279eec8d0af4a4017fd0be5af32fc657b362862ab38c`이다.
설치·Developer ID 서명·공증·pluginval·실제 DAW/AU host scan은 수행하지 않았다.

## 2026-08-30 — 상용 안정성 하드닝 재검증

### 코드 변경

- YANG 기본값에서 디지털 무음이 발생하지 않도록 짝수 배음 생성 경로를 교정하고,
  비유한 입력은 재귀 상태에 들어가기 전에 무음으로 격리했다.
- `LevelMatcher` 에너지 누적을 `double`로 승격해 큰 유한 샘플이 영구적인 `Inf` 보상을
  만들지 않게 했고, 스테레오 링크 에너지를 파형 합이 아닌 채널 전력 평균으로 계산해
  위상에 따른 볼륨 착시를 제거했다.
- Yin/Yang·입력·믹스·출력 파라미터를 10 ms 무할당 스무더로 처리하고, envelope/low-pass
  계수를 `prepare` 시 캐시해 steady-state 오디오 콜백의 반복 `exp` 계산을 제거했다.
  dB→gain `pow`도 trim 값이 바뀔 때만 다시 계산한다. DC pole은 41.66 ms 시간상수로
  샘플레이트에 맞춰 계산한다.
- 호스트 bypass를 공개 `bypass` 파라미터에 연결하고 `reset()`에서 DSP 경로·지연·히스토리·
  품질 전환·미터를 초기화했다. bypass 전환은 상관 신호에서 unity가 유지되는 선형 램프를 쓴다.
- 품질 변경 prime은 전체 입력 히스토리를 재생하지 않고 최신 준비 블록 1개로 제한했다.
  따라서 전환 콜백은 최대 prime 1회 + 현재 블록 1회로 bounded 된다.
- VST3 fast-scan 메타데이터를 보존하도록 `VST3_AUTO_MANIFEST TRUE`를 유지하고,
  JUCE helper의 앰퍼샌드 경로 제약을 피하는 out-of-tree Release 경로를 사용한다.
  최종 `Contents/Resources/moduleinfo.json` 존재 여부는 별도 CTest로 검사한다.

### 검증 결과

| 검증 | 명령/환경 | 결과 |
|---|---|---|
| 코어 DSP CTest | `build-core`, `ctest --test-dir build-core --output-on-failure` | 4/4 통과 |
| 플러그인 계약 회귀 | `./build-plugin-contract/YinYengPluginTests` | 통과 — host bypass/reset, 무음, 위상, 품질 전환 계약 포함 |
| 품질/호스트 매트릭스 | `YinYengPluginTests` — 44.1/48/96/192 kHz × 32/64/1024, mono 96 kHz | 통과 — 유한 출력·동일 latency |
| Release 포맷 빌드 | JUCE 8.0.4, `/private/tmp/yinyeng-hardening-804`, `cmake --build ... --target YinYeng_All` | 통과 — VST3/AU/Standalone 생성 |
| Release CTest | `ctest --test-dir /private/tmp/yinyeng-hardening-804 --output-on-failure` | 8/8 통과 |
| UIShot | CTest가 생성한 `uishots-ctest` 3종 | 통과 — 기본/최소/최대 크기 PNG 생성, `view_image` 육안 확인 |
| VST3 manifest | `YinYengVST3Manifest` CTest | 통과 — `Contents/Resources/moduleinfo.json` 존재·비어 있지 않음 |
| ad-hoc 코드 검증 | `codesign --verify --deep` | VST3 통과. AU/Standalone은 JUCE linker ad-hoc 서명의 resource-envelope 오류로 실패 |
| targeted AU validator | `auval -v aufx Yy01 Eons` | 실패 — AU를 시스템 Components 경로에 설치하지 않아 Component를 찾지 못함 |

JUCE 8.0.14는 이 머신에 checkout이 없어 해당 버전 configure는 수행하지 못했고,
설치·Developer ID 서명·공증·`pluginval`·실제 DAW/AU host scan은 아직 수행하지 않았다.
현재 Release 산출물은 검증용 ad-hoc 상태이며 배포 승인으로 간주하지 않는다.

## 2026-08-29 — 태극 마크로 노브 블렌드 (A2+A1 시각 통합)

### 배경

사용자가 A2(독립 로터리 두 개, DSP 계약 유지)를 인터랙션으로 확정한 뒤 "섞어보"라며
A1(전체가 하나로 살아 움직이는 느낌)의 시각적 통합을 위임. DSP 계약상 yin/yang은
독립 float(0~1) 매크로로 남아야 하므로(프리셋 예: Odd Ritual yin=0.91/yang=0.06),
A1의 단일 회전 병합은 배제. A3(태극 곡선 위 점 직접 드래그)는 JUCE 표준 키보드 넛지·
더블클릭 리셋·자동화 컨텍스트 메뉴·툴팁을 희생하므로 배제. 대신 중앙 태극 엠블럼과
동일한 콤마(comma) 패스를 두 노브 표면에 얹어 "노브 두 개 + 중앙 엠블럼"이 하나의
태극 문양 조각으로 읽히도록 하고, 콤마의 밝기가 각 노브의 실시간 값에 반응하게 만들어
A1의 "살아있는 유기체" 느낌을 시각적으로만 결합했다.

### 변경 사항 (Source/PluginEditor.cpp)

- `buildYinComma()` 분리 — 중앙 엠블럼(`drawTaiji`)과 노브 페이스가 공유하는 콤마 경로
- `drawTaiji()`에 `yinLevel`/`yangLevel` 파라미터 추가 — 중앙 엠블럼의 눈이 실제 매크로
  값에 비례해 밝기·크기 반응
- `YinYengLookAndFeel::drawRotarySlider()`에 태극 콤마 워시 추가 — YIN 노브는 중립 방향,
  YANG 노브는 180도 대칭 회전, 알파값이 `sliderPos`(0~1)에 비례해 밝아짐. 값 트랙·틱
  링·포인터·중앙 텍스트보다 아래 레이어에 그려 기존 요소를 가리지 않음
- `emblemRepaintArea()` / `repaintEmblem()` 추가 + 두 매크로 슬라이더의
  `onValueChange` 연결 — 코드 리뷰 지적에 대한 실측 재검증 결과 확인된 결함 수정.
  중앙 태극 엠블럼은 에디터 자신의 `paint()`에서 두 노브 사이 간격에 그려지는데,
  JUCE의 `Component::internalRepaint`는 자식이 무효화한 사각형만 부모로 전파하므로
  (`juce_Component.cpp:1595`) 슬라이더 어태치먼트만으로는 엠블럼 영역이 갱신되지 않았다.

### 검증 결과

| 검증 | 명령 | 결과 |
|---|---|---|
| YinYengUIShot 재빌드 | `cmake --build build-plugin-contract --target YinYengUIShot --parallel 4` | 통과, 경고 없음 |
| 코어 CTest | `ctest --test-dir build-core --output-on-failure` | 4/4 통과 |
| UI 렌더 (기본값 0%/0%, 3사이즈) | `YinYengUIShot uishots` (820×560/980×640/1180×760) | 통과 — 콤마 워시가 트랙·틱·포인터·라벨과 겹치거나 클리핑되지 않음, `view_image`로 육안 재확인 완료 |
| UI 렌더 (비대칭값 YIN 82%/YANG 35%, 임시 검증 후 원복) | `Tests/UIShot.cpp`를 `setValueNotifyingHost()`로 임시 패치 → 별도 폴더에 렌더 → 육안 확인 → `git diff Tests/UIShot.cpp`로 원복 검증 | 통과 — 값이 높을수록 콤마가 뚜렷해지는 반응성 확인, 코드는 완전히 원복(diff 없음) |
| 엠블럼 무효화 실측 (수정 전) | 임시 `CachedComponentImage` 프로브로 무효화 사각형 기록, yin 파라미터를 `setValueNotifyingHost(0.85)`로 변경 | **결함 확인** — 무효화된 영역은 슬라이더(74,102,368,368)와 미터뿐, 엠블럼 간격(442,102,96,368)은 한 번도 무효화되지 않음 |
| 엠블럼 무효화 실측 (수정 후) | 동일 프로브 재실행 | 통과 — `442 102 96 392` 사각형이 값 변경마다 무효화됨 |
| 회귀 테스트 승격 | `YinYengEditorContractTests`에 `testMacroChangesInvalidateTheTaijiEmblem()` 추가 | 통과. 수정을 일시 제거한 음성 대조에서 `FAIL: changing yin did not invalidate the taiji emblem area` (exit 1)로 결함을 실제로 검출함을 확인 |

`Tests/UIShot.cpp`와 `Tests/RepaintProbe.cpp`는 검증 전용 임시 코드였으며 모두
원상 복구·삭제되었다(`git status`에 잔여물 없음).

정정: 이전 판의 "실시간 반응 검증 완료" 표현은 과했다. `createComponentSnapshot(..., true, ...)`은
부모 전체를 강제로 다시 그리므로 스크린샷만으로는 무효화 결함을 잡을 수 없다. 실시간 반응은
위의 무효화 실측과 새 회귀 테스트로 별도 검증했으며, 스크린샷은 레이아웃·클리핑 증거로만 취급한다.

검증용 임시 렌더 폴더는 삭제되었고, `uishots/`에는 기본값(0%/0%) 상태의
최종 스크린샷 3장만 최신 상태로 재생성되어 있다.

전체 JUCE 플러그인(VST3/AU) 빌드·설치·pluginval·실제 DAW 로딩 검증은 이번 순수
시각 블렌드 작업 범위에서는 다시 수행하지 않았다 (2026-08-28 항목의 전체 빌드 결과 참고).

## 2026-08-28 — 상용급 리디자인 검증

### 실행 결과

| 검증 | 명령 | 결과 |
|---|---|---|
| 코어 클린 빌드 (Release, PLUGIN=OFF) | `cmake -S . -B build-core-clean -DYINYENG_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release && cmake --build build-core-clean --parallel 6` | 통과 (경고 없음) |
| 코어 CTest | `ctest --test-dir build-core-clean --output-on-failure` | 4/4 통과 |
| 전체 클린 빌드 (Release, VST3/AU/Standalone) | `cmake -S . -B /tmp/YinYengDev-build-plugin-clean -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/YinYengDev-build-plugin-clean --parallel 6` | 통과, `YinYeng_artefacts/Release/VST3/YinYeng.vst3` 생성 |
| 전체 CTest | `ctest --test-dir /tmp/YinYengDev-build-plugin-clean --output-on-failure` | 6/6 통과 |
| UI 렌더 3사이즈 육안 검사 | `YinYengUIShot /tmp/yy_uishots` (820×560 / 980×640 / 1180×760) | 통과 — 클리핑·겹침·잘린 라벨 없음 |
| pluginval `--strictness-level 10` | — | NOT RUN — pluginval unavailable |
| `auval -v aufx Yy01 Eons` | — | NOT RUN — AU not installed by explicit scope |

### 테스트 스위트 (6종)

- `YinYengDSPTests` — 안전성·유한성·블록 분할 일치·오버샘플링 경로
- `YinYengLevelMatcherTests` — auto-gain 레벨 매칭(볼륨 착시 방지)
- `YinYengFactoryPresetTests` — 24 프리셋 이름/값 고유성, 범위, 카테고리 카운트 {6,6,4,4,4}
- `YinYengPresetRenderTests` — 보컬·킥·스네어·드럼버스 픽스처 렌더 안전성, auto-gain ±6 dB,
  **Goertzel 스펙트럼 분석으로 YIN=홀수(3·5·7차) / YANG=짝수(2·4·6차) 지배 실증**,
  크리에이티브 뱅크가 보컬·버스 뱅크보다 THD 1.25배 이상 높음
- `YinYengPluginTests` — 프로세서/상태 계약
- `YinYengEditorContractTests` — 에디터 컨트롤·리사이즈 한계 계약

### 하모닉 성격 측정 (220 Hz 사인, 기본 대비 dB)

| 프리셋 | yin | yang | 홀수 배음 | 짝수 배음 |
|---|---|---|---|---|
| Odd Ritual | 0.91 | 0.06 | −2.78 dB | −26.03 dB |
| Even Bloom | 0.12 | 0.89 | −23.55 dB | −6.06 dB |
| Snare Crack | 0.19 | 0.74 | −19.50 dB | −7.82 dB |
| Body | 0.62 | 0.08 | −10.00 dB | −25.95 dB |

보수적 뱅크 최대 THD 0.3938 vs 크리에이티브 뱅크 최소 THD 0.5643.

### 수행하지 않은 항목

**Not performed: installation, signing, notarization, installer.** 사용자 지시에 따라
설치·코드사인은 보류했다. 따라서 DAW 실사용 검증(Task 10)과 `auval`은 아직 미수행이며,
위 결과는 소스·빌드·자동화 테스트·오프스크린 UI 렌더링 범위의 증거다.

---

## 2026-08-27 (이전 회차)

### 결과

| 검증 | 결과 |
|---|---|
| DSP 정적 빌드 (`YINYENG_BUILD_PLUGIN=OFF`) | 통과 |
| CTest: DSP smoke/safety 테스트 | 1/1 통과 |
| JUCE VST3/AU/Standalone 컴파일 | 통과 |
| 에디터 UI/APVTS 연결 컴파일 | 통과 |
| JUCE 빌드 후 CTest | 1/1 통과 |
| ASan/UBSan CTest (`detect_leaks=0`, macOS 지원 제약) | 1/1 통과 |

테스트는 48 kHz, 4096 샘플의 스테레오 톤을 사용해 다음을 확인한다.

- bypass 및 활성 처리 시 신호가 사라지지 않는지
- NaN/Inf와 과도한 출력이 없는지
- 3개 Yin 및 4개 Yang 알고리즘이 모두 실행되는지
- 멀티밴드와 4x 오버샘플링 경로가 안정적인지
- 동일한 스테레오 입력이 동일하게 유지되는지
- 모노 aliasing 포인터 경로가 정상인지
- 비정상 파라미터(NaN/Inf/범위 초과)가 안전하게 정규화되는지
- 단일 블록과 분할 블록 처리 결과가 일치하는지
- 임펄스·19 kHz 스트레스 입력이 안정적인지
- 2x/4x 오버샘플링 경로가 서로 구분되고 bounded인지

에디터에는 Input/Yin/Yin Curve/Yang/Yang Mix/Tape/Tape Bias/Tape Mix/Dry-Wet/Output
슬라이더와 Yin/Yang 알고리즘, 2x/4x 오버샘플링, Multiband 선택 컨트롤을 배치하고
APVTS attachment로 자동화·상태 트리를 연결했다. 이번 전체 빌드에서 이 연결부까지
컴파일 및 링크를 확인했다. 타이틀 영역에는 외부 리소스 없이 JUCE Graphics로
렌더링하는 Yin-Yang 벡터 로고를 추가했다.

## 재현 명령

```sh
cmake -S . -B build-core -DYINYENG_BUILD_PLUGIN=OFF
cmake --build build-core --parallel 4
ctest --test-dir build-core --output-on-failure
```

JUCE 전체 포맷 빌드는 다음과 같다.

```sh
cmake -S . -B build-plugin -DYINYENG_BUILD_PLUGIN=ON
cmake --build build-plugin --parallel 4
```

현재 작업 경로의 `Yin&Yeng` 앰퍼샌드 때문에 JUCE의 macOS VST3 후처리
셸 명령이 경로를 분리하는 문제가 있다. 따라서 전체 포맷 빌드는 동일
소스를 앰퍼샌드가 없는 임시 심볼릭 링크 경로에서 검증했으며, 컴파일과
CTest 모두 통과했다. 소스 코드의 오류가 아니라 JUCE/CMake 후처리 명령의
경로 quoting 문제다.

## 남은 출시 전 검증

- 현재 7-tap FIR 기반 oversampler를 polyphase half-band bank로 고도화
- 실제 플러그인 호스트에서 parameter automation/state restore 검증
- golden-file/null test 및 THD/aliasing 측정
- `auval` 및 Steinberg validator 실행

`/usr/bin/auval` 실행 파일은 확인했으나, 빌드된 AU bundle을 시스템
Audio Unit Components 경로에 설치하지 않은 상태에서는 Component를 찾지
못해 검증이 중단된다. 설치 권한을 포함한 배포 환경에서 다음 단계로
`auval -v aufx Yy01 Eons`를 실행해야 한다.
