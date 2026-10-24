# Yin & Yeng test report

## 2026-10-24 — 기본 품질 티어 High 전환 (A안 적용)

공개 `quality` 파라미터의 기본 인덱스를 Normal(1)에서 High(2)로 바꿨다. 신규
인스턴스는 High로 시작하고, 저장된 세션은 파일에 기록된 티어를 그대로 복원한다.
Eco와 Normal은 CPU를 위해 남겨 두지만, T3의 −60 dB 별칭 계약은 High만 만족한다.
기본 CPU는 오프라인 측정에서 9.9 %에서 38.1 %로 늘었다(3.9배). 이는 DAW 실시간
CPU·드롭아웃 증거가 아니며 T10에서 별도로 검증해야 한다.

### 결과

| 항목 | 결과 |
|---|---|
| 기본 티어 계약 | `quality` 인덱스 기본값 **2 (High)**, 선택지는 Eco/Normal/High 유지 |
| 저장 세션 복원 | **PASS** — Eco(0)을 저장·복원한 뒤 0 유지. 새 기본값 High보다 저장값 우선 |
| CTest | **12/12 통과** (19.29 s, 전체 번들 재링크 후) |
| 프리셋·UI·매니페스트 | `FactoryPresetTests`, `EditorContractTests`, `UIShot`, `VST3Manifest` 모두 통과 |
| pluginval 1.0.4 strictness 10 | VST3/AU × arm64/x86_64 **4/4 SUCCESS** (GUI 테스트 제외) |
| AQG `core` | **PASSED** — adapter·CTest 포함, 새 재링크 산출물 기준 |
| 품질 단위 테스트 | **82/82 통과** (0.567 s, `PYTHONPATH=quality /tmp/venv/bin/python3 -m unittest discover -s quality/tests -t quality`) |
| 테스트 바이너리 | `YinYengPluginTests` `9dc57308d61bd297…`, `YinYengEditorContractTests` `d08b32271a7f4177…` |
| 재링크 산출물 | VST3 `fafd12773199f3a8…`, AU `e433ae826e199079…` (둘 다 universal) |

저장 세션 계약은 `testStateRoundTripPreservesAllPublicParametersAndPresetTree`에서
Eco를 저장한 뒤 복원 인덱스가 0인지 직접 확인하도록 강화했다. 이전처럼 High를
저장하면 새 기본값과 구분되지 않아 마이그레이션을 증명하지 못한다.

미수행: 실제 DAW 로드와 고정 부하에서의 CPU·드롭아웃, 블라인드 청취, 플러그인
서명·공증. A안의 음질 근거는 `docs/validation/2026-10-24-high-16x-alias/REPORT.md`의
7.4 kHz YIN −71.1 dB 측정이며, 이번 실행은 그 기본값 선택이 코드와 상태 계약에
반영됐는지만 검증한다.

## 2026-10-24 — T7 Auto Gain 60 Hz 수치 계약 (측정 전용)

`YinYengQualityRender` SHA256 `9835f70a…`(High, 48 kHz, 512 샘플)로 공식 T7과
프로그램 재료 진단을 실행했다. 소스·DSP는 바꾸지 않았다.

### 결과

| 항목 | 결과 |
|---|---|
| 60 Hz hot (0.8), AG on | **PASS** — 100 ms 엔벨로프 범위 1.743962e-6 dB |
| 60 Hz mid (0.3), AG on | **PASS** — 1.329324e-6 dB |
| dual-mono linked | **PASS** — 1.700422e-6 dB |
| 60 Hz AGC 보정 | hot −0.082541 dB / mid −0.052067 dB |
| 1 kHz·핑크·보컬 정적·드럼 보정 궤적 | 최대 0.134855 dB (보컬, 열 드리프트 포함) |
| 보컬 휴지부 재개 | −0.193100 dB; 실제 프로그램·청취 판정 아님 |
| CTest | 12/12 통과 (17.57 s) |
| 품질 단위 테스트 | 82/82 통과 (1.687 s, `uv run --with numpy`) |
| 증거 검증 | `verify_t7_v2.py` 통과 — 722개 float 유한, 27개 WAV 경로·기록 해시 확인, 공식 산출물은 이전 실행과 바이트 동일 |
| 블록 크기 스윕 | 32/64/128/256/512/1024/2048 전 구간 **바이트 단위 동일**; T7 60 Hz 세 자극 모두 PASS, 512는 정본 WAV 해시와 일치 |

60 Hz 계약 통과는 AGC 자극이 약한 조건의 수치 계약일 뿐이다. 실제 보컬·음악·드럼
프로그램, 블라인드 청취, true mono 호스트 라우팅, DAW 로드·CPU는 **미수행**이다. 오프라인 렌더의
블록 크기 불변성은 확인했지만, 호스트가 넘기는 블록·레이턴시·스케줄링은 별도 게이트다.

증거: [`docs/validation/2026-10-24-t7-auto-gain/REPORT.md`](docs/validation/2026-10-24-t7-auto-gain/REPORT.md)

## 2026-10-24 — T8 모노 버스 합산 / T9 전환 위생 (측정 전용, 소스 변경 없음)

제품 renderer(High, 48 kHz)로 모노 버스 합산과 바이패스·믹스·티어 전환을
측정했다. `Source/**`는 바꾸지 않았다.

| 항목 | 결과 |
|---|---|
| T8 dual-mono 다운믹스 손실 | **−4.0e−7 / +1.3e−6 dB** (기준 ≤ 1.0 dB) |
| T8 실제 1채널 버스 손실 | **−6.2e−7 / +1.3e−5 dB** |
| T8 하네스 충실성 | 스테레오 입력에서 제품과 출력 바이트 동일 (`a064fe30…`) |
| T9 바이패스 전환 | 스텝 초과 0 dB, 1 ms RMS 스웰 +0.144 dB |
| T9 믹스 전환 | 스텝 초과 0 dB, 스웰 +0.190 dB |
| T9 티어 전환 | **+3.734 dB 벌지** (96 kHz, q2→q0, 10 kHz; 48 kHz·64에서 +3.512). 레이트 3.2–3.7 dB, 블록 32–1024 3.0–3.5 dB. 클릭 아님, 등전력 크로스페이드 구조 |
| T9 옛 계약 | `≤ −60 dBFS 스텝`은 측정 불가 — 10 kHz 풀스케일 사인의 정상 표본 스텝이 +1.635 dBFS |

T8은 dual-mono만 입증했다. 비상관·패닝·반위상 스테레오와 실제 DAW 모노 트랙은
미측정이다. T9의 티어 전환 벌지 수정은 `Source/PluginProcessor.cpp` 크로스페이드
형상과 새 DSP 상태 이전 API를 건드리므로 **티어 A 승인과 계약 재측정이 선행**한다.
`/tmp` 후보(상태 이전 + 선형 페이드)는 적합 잔차를 1.720 → 0.232 dB로 낮췄지만
제품에는 적용하지 않았다.

증거: [`docs/validation/2026-10-24-session-gates/REPORT.md`](docs/validation/2026-10-24-session-gates/REPORT.md)

## 2026-10-24 — yin-hot 바닥의 원인 규명 (측정 전용, 음질 변경 없음)

yin-hot 최악값(−57 dB)이 어디서 오는지 확정했다. 답은 **입력 주파수**이며,
오버샘플링 깊이도, 드라이브 프리필터도, ADAA 차수도 아니다.
이번 회차는 **Source를 바꾸지 않았다.** 후보 수정 5개 중 3개는 측정으로 기각했다.

> **정정 (16x 회차, 같은 날).** 아래 "오버샘플링 깊이는 원인이 아니다"는 한 단계
> (192→384 kHz)에서만 성립한다. High를 16x(768 kHz)로 올리면 7.4 kHz YIN은
> −45.7 → −71.1 dB(+25 dB), 10 kHz는 −55.5 → −68.7 dB(+13 dB)로 움직인다
> (`docs/validation/2026-10-24-high-16x-alias`). 커널 가장자리 기전은 유지되지만
> 깊이를 원인이 아니라고 쓴 결론은 철회한다. 아래 표의 절대값도 H128·짧은 창
> 기준이라 인용하지 않는다.

### 무엇을 확정했나

48 kHz, yin=1, 진폭 0.8, 단일 톤, Blackman-Harris 지상 진실(128 고조파):

| 입력 | Eco | Normal | High |
|---:|---:|---:|---:|
| 9.0 kHz | −61.09 | −61.08 | −64.35 |
| 9.5 kHz | **−52.54** | **−52.54** | −60.42 |
| 10.0 kHz | −57.63 | −57.64 | −60.85 |
| 11.0 kHz | −63.63 | −64.28 | −66.29 |

같은 9.5 kHz를 96 kHz 호스트(Normal 내부 8x)로 재면 **−52.54 dB로 같다.**
오버샘플링을 두 배로 늘려도 바닥이 움직이지 않았다.

원인은 오버샘플러 하프밴드 커널의 통과대역 가장자리다. `Dsp/Oversampling.h`의
71탭 커널을 그대로 옮겨 응답을 계산하면 48 kHz 호스트 기준 10.3 kHz까지 평탄하고,
11.3 kHz에서 −1 dB, 12 kHz에서 −6 dB, 13.4 kHz에서 −44 dB다.
`Oversampling.h` 주석의 "passband flat to 20.6 kHz"와 맞지 않는다.

### 검증 (현 트리, `/tmp/q-gate` Release)

| 항목 | 결과 |
|---|---|
| `ctest` | **12/12 통과** |
| AQG `core` | **PASSED** |
| `pluginval` strictness 10 VST3 / AU | **SUCCESS / SUCCESS** |
| `auval -v aufx Yy01 EEFL` | **AU VALIDATION SUCCEEDED** |
| `quality_order.py` 48 kHz | 중앙값 −72.61 / −72.60 / −75.97, yin-hot 최악 −56.49 (T3 MISS) |
| sound-review 최악 HF 폴드 | −56.50 / −56.49 / −59.78 |
| 오프라인 30초 렌더 CPU | Eco 10.7x, Normal 10.7x, High 5.4x |

Eco와 Normal은 별칭도 비용도 사실상 같다. 두 티어의 차이는 51탭/71탭 커널뿐이다.

### 기각한 후보

- **드라이브 tanh ADAA-2** — 별칭 +0.47 dB, 대신 1 kHz 기본파 −0.39 dB. 레벨 중립 계약 위반.
- **프리필터 재배치(2차 + 이동)** — 12 kHz 1% 에너지 기준 등가로 설계해도 3 kHz에서 −1 dB가 넘게 변해 10 kHz 프로브의 별칭이 5 dB 악화된다.
- **프리필터 제거** — 18/19 kHz 차이음 0.01411 → 0.01441, 12–15 kHz 잔차도 악화.

### 보고되지 않았던 것 두 가지

- 4차 프리필터가 1 kHz 저차 고조파를 4.4–7.4 dB 깎았다(H3: −76.17 → −80.60 dBFS @ 0.1). 기존 리포트는 10 kHz 대역 밖 수치만 남겼다.
- 드라이브 리미터 보상이 레벨에 따라 기울어진다(0.5–0.9 구간 입력 1 dB당 출력 1.31 dB).

상세: [`docs/sound-quality-review/2026-10-24-yin-hot-ceiling/REPORT.md`](docs/sound-quality-review/2026-10-24-yin-hot-ceiling/REPORT.md)

### 미수행

44.1/88.2/176.4 kHz 호스트의 커널 가장자리 이동, 블라인드 청취, 실제 곡 소재 확인,
DAW 로드, CPU 소크, 서명·공증. 새 음질 변경 없음 — 다음 티어 A 작업의 판단 근거만 남겼다.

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

> 이 표는 H32·짧은 창 값이다. H256·2 s 정착 재측정은 Eco/Normal 44.1/48/96/192 =
> −56.10/−56.28/−56.29/−59.48, High = −66.35/−69.78/−69.70/−69.72이다.
> 192 kHz −61.44와 "티어 수렴"은 철회한다. 아래 회귀 바와 이 표의 숫자를 현재
> 판정에 쓰지 않는다.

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
