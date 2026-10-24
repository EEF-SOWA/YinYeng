# High 16x 오버샘플링과 가청 대역 계약

- 작성: 2026-10-24
- 대상 트리: `feat/ui-hardware-polish` @ `3f7a961` + 미커밋 WIP, Release / Ninja, WDF ON, drive ADAA2 off
- 측정 머신: Apple M1 Ultra, macOS 15.7.9
- 티어: 계측 수정은 계측 도구(`quality/`)만, DSP 변경(`Source/DSP/**`)은 티어 A다.

## 1. 결론

1. **계측 결함 3건을 먼저 고쳤다.** (a) `analysis_window()`가 10 kHz 고정이라 5/7.4 kHz 측정에서 DFT 누설이 별칭으로 집계됐다. (b) `analyse_alias()`의 H2–H32 스캔은 16x 내부 레이트에서 접히는 H33 이상을 보지 못했다 — 44.1 kHz 10 kHz High는 H32 −99.24 dB, H256 −65.27 dB다. (c) 워밍업 4096 표본은 16x 경로의 기동 과도 안이라 0.093 s 창에서 High가 −47 dB까지 읽혔다. 세 결함을 모두 고친 값만 이 문서의 판정에 쓴다.
2. **High를 16x로 올렸다.** 48 kHz에서 4단계, 96 kHz 3단계, 192 kHz 2단계, 384 kHz 1단계다. 내부 레이트를 768 kHz 근처로 고정해, 호스트 레이트가 올라가도 같은 지점에서 접힌다.
3. **가청 대역(≤20 kHz) T3는 High만 4개 레이트 전부 통과한다.** H256·2 s 정착, 10 kHz, 진폭 0.8 기준 High는 −66.35 / −69.78 / −69.70 / −69.72 dB(44.1/48/96/192 kHz)로 목표 −60 dB를 최소 6.35 dB 여유로 통과한다. Eco·Normal은 −56.10 / −56.28 / −56.29 / −59.48 dB로 **네 레이트 전부 미달**이다. 192 kHz가 0.5 dB 모자란 것이 새로 드러났고, 종전 "192 kHz만 통과" 주장은 철회한다.
4. **T1/T2 중앙값은 H256·정착에서도 통과한다.** 44.1 −71.43/−71.42/−81.81, 48 −71.65/−71.64/−85.45, 96 −71.66/−71.64/−85.05, 192 −75.00/−74.96/−85.18 dB(Eco/Normal/High). 종전 §3.3의 "96 kHz가 구 바이너리보다 4 dB 나쁘다"는 **H32·콜드 창이 만든 허위 회귀**였다. 구 바이너리를 같은 조건으로 재측정하면 Eco/Normal은 소수점까지 같고(−71.66/−71.64), 16x가 바꾼 것은 High뿐이다. High는 구 −59.44 dB에서 신 −69.70 dB로 10.26 dB 깨끗해졌다(§3.3).
5. **전대역(full-Nyquist) 광대역 잔차는 별개다.** High의 full-band 값은 96 kHz에서 −52.3 dB로 여전히 나쁘다. 그 성분은 20 kHz 위에 접히므로 들리지 않는다는 것이 이번 회차의 계약이고, 회귀 바는 그대로 유지한다.
6. **7.4 kHz YIN이 새 차단 요인이다.** 48 kHz YIN Eco/Normal −45.74 dB, BAL −51.22 dB, High −71.12 dB. 44.1 kHz −47.94 / 96 kHz −45.72로 **레이트 무관**이므로 4x 경로 한계다. 2차 prefilter 후보(B2)는 −48.24 dB로 2.5 dB 회복하지만 10 kHz peak가 0.733→0.889로 올라 0.88 ceiling에 닿는다. 채택하지 않는다(§4, §5).
7. **wet ceiling은 0.88 wide knee를 유지한다.** 더 좁은 knee 후보는 H256·정착에서 5/10 kHz 뜨거운 YANG이 5.9~10.9 dB 나빠 기각했다(§5). 종전 기각 사유였던 peak 상승은 재현되지 않았다.
8. **자동 게이트와 Universal 검증은 통과했다.** AQG `core`와 CTest 12/12(기본 High 재링크 후 19.29 s)가 통과했고, universal VST3/AU는 arm64와 `x86_64`에서 모두 pluginval strictness 10을 통과했다. 이는 로드·UI·청취·서명 증거가 아니다(§7).

## 2. 계측 수정 (`quality/`)

| 파일 | 수정 | 이유 |
|---|---|---|
| `quality/quality_order.py` | `analysis_window(..., frequency_hz=FREQUENCY_HZ)` | 창 길이를 10 kHz 기준으로만 스냅해, 5 kHz 측정이 정수 주기가 아니었다 |
| `quality/sound_review.py` | `analyse_alias(..., max_alias_hz=None)` | "별칭"과 "가청 대역 밖으로 접힌 별칭"을 구분할 수단이 없었다 |
| `quality/quality_order.py` | `--max-alias-hz`, JSON `max_alias_hz`, 리포트 문구 | 위 계약을 게이트 CLI까지 전달 |
| `quality/quality_order.py` | `--harmonic-limit` (기본 32, 수렴값 256), JSON `harmonic_limit` | H32는 16x 내부 레이트에서 접히는 H33+를 세지 않는다. 256은 128↔512 차가 ≤0.15 dB인 수렴점이다 |
| `quality/quality_order.py` | `--settle-seconds`, JSON `settle_seconds` | 워밍업 4096 표본이 16x 기동 과도 안이다. 2.0 s 정착 후 0.25 s 본문을 잰다 |
| `quality/tests/` | 창 스냅·상한·정착 회귀 테스트 4개 | 위 세 결함이 다시 들어오면 실패한다 |

`--max-alias-hz`를 주면 `assert_yin_hot_floor`는 건너뛴다. 회귀 바는 full-Nyquist로 측정된 값이라 다른 양에 그대로 적용하면 안 된다. 중앙값 검사(`assert_quality_order`)는 그대로 돈다. 테스트 3개(`AnalysisWindowTests`), 1개(`test_alias_cap_ignores_folds_above_the_hearing_band`), 1개(`test_alias_scan_limit_covers_folds_above_order_32`), 1개(`test_settled_window_skips_the_startup_transient`)를 추가했다.

기본값은 `HARMONIC_LIMIT = 32`와 4096 워밍업을 유지한다. 커밋된 회귀 바(`YIN_HOT_REGRESSION_DB_BY_RATE`)가 그 조건에서 측정된 값이기 때문이다. 기본값을 256·2 s로 바꾸는 것은 품질 툴링 오너의 재기준화 결정이며, 이번 회차에는 하지 않았다. 즉 **기본 게이트 실행은 여전히 이 문서가 철회한 값을 낸다.** 2026-10-24 재실행 기준 `quality` 테스트는 82개 전부 통과한다.

## 3. 레이트별 게이트 (제품 renderer)

프로브: `yin=1.0`, 10 kHz, 진폭 0.8, H256, 2.0 s 정착 + 0.25 s 본문. 값은 dBc, 낮을수록 깨끗하다. 원본은 `evidence/quality-order-settled-*.json`.

### 3.1 yin-hot 가청 대역 ≤20 kHz — T3 판정용

| 레이트 | Eco | Normal | High | High 판정 | Eco/Normal |
|---:|---:|---:|---:|---|---|
| 44 100 | −56.10 | −56.10 | **−66.35** | 통과 (마진 6.35 dB) | 미달 |
| 48 000 | −56.28 | −56.29 | **−69.78** | 통과 (마진 9.78 dB) | 미달 |
| 96 000 | −56.29 | −56.29 | **−69.70** | 통과 (마진 9.70 dB) | 미달 |
| 192 000 | −59.50 | −59.48 | **−69.72** | 통과 (마진 9.72 dB) | 미달 (0.5 dB) |

T3는 "최악 폴드 성분, 전 티어 ≤ −60 dB"이므로 **Eco/Normal이 있는 한 T3는 실패**다. High만 통과한다. 192 kHz Eco/Normal은 −59.5 dB로 목표에 0.5 dB 모자란다 — 종전 보고의 "192 kHz만 통과(−61.6)"는 H32·콜드 창이 만든 값이라 철회한다.

### 3.2 중앙값 — T1/T2

여섯 케이스(yin/yang/bal × 0.4/0.8 진폭)의 중앙값이다. H256, 2.0 s 정착.

| 레이트 | Eco | Normal | High | 목표 |
|---:|---:|---:|---:|---|
| 44 100 | −71.43 | −71.42 | −81.81 | — |
| 48 000 | −71.65 | −71.64 | −85.45 | ≤ −70 |
| 96 000 | −71.66 | −71.64 | −85.05 | ≤ −70 |
| 192 000 | −75.00 | −74.96 | −85.18 | — |

T1(48 kHz)과 T2(96 kHz)는 Eco/Normal 1.6 dB, High 15 dB 이상 여유로 통과한다.

### 3.3 16x의 실제 효과 — 구/신 바이너리 동일 조건

구 바이너리 `/tmp/q-gate/YinYengQualityRender`(sha256 `e26a9601…`)와 신 바이너리를 같은 H256·2 s 조건으로 돌렸다.

| 레이트 | 구 High | 신 High | High 개선 | Eco/Normal |
|---:|---:|---:|---:|---|
| 44 100 | −63.31 | −66.35 | +3.04 dB | 구 = 신 |
| 48 000 | −59.48 | −69.78 | +10.30 dB | 구 = 신 |
| 96 000 | −59.44 | −69.70 | +10.26 dB | 구 = 신 |
| 192 000 | −59.48 | −69.72 | +10.24 dB | 구 = 신 |

Eco/Normal은 구/신이 소수점까지 같다(예: 96 kHz −71.664/−71.643). 16x는 High에만 걸리므로 당연한 결과다. **종전 §3.3의 "96 kHz 중앙값이 4 dB 나쁘다"는 H32·콜드 창이 만든 허위 회귀였다.** 192 kHz에서는 구 바이너리 Normal·High가 같은 값이었고, 신 바이너리에서 10.24 dB 벌어진다(T13).

### 3.4 96 kHz prefilter 차수 실험 (참고, 채택 안 함)

96 kHz, 10 kHz, `yin=yang=1`, 진폭 0.8, H256·정착. AB/A0/B0/AB0/B2는 프리필터 차수를 바꾼 실험 빌드다.

| renderer | Eco | Normal | High |
|---|---:|---:|---:|
| AB (4차 A + 4차 B) | −56.29 | −56.29 | −69.69 |
| A0 (A만 4차) | −56.29 | −56.29 | −69.70 |
| B0 (B만 2차) | −57.04 | −57.06 | −70.91 |
| AB0 (둘 다 2차) | −57.12 | −57.13 | −70.89 |
| B2 (B 2차) | −57.04 | −57.06 | −70.91 |

차이는 B(4차 prefilter)에서 온다. A는 독립 원인이 아니다. 다만 48 kHz에서 B2는 10 kHz peak를 0.733→0.889, 7.4 kHz peak를 0.802→0.917로 올린다. 0.88 ceiling이 걸리는 구간이 넓어지므로 채택하지 않는다(§4.4).

## 4. 제품 renderer 5/7.4/10 kHz 매트릭스 (4개 레이트)

`YinYengQualityRender`(sha256 `9835f70a…`)로 5 kHz·7.4 kHz·10 kHz, yin/yang/bal, 진폭 1.0, 3티어를 돌렸다. 108행 원본은 `evidence/alias-floor256.json`이다. H256 스캔(내부 레이트 폴드 모델)과 `residual20k`의 차는 중앙값 0.00 dB이고, 0.5 dB를 넘는 행은 5건이다 — 48 kHz BAL 5k q2 0.54, 192 kHz BAL 5k q2 0.64, YIN 5k q2 0.95, YANG 7.4k q2 2.00, YANG 5k q2 7.45 dB. 다섯 행 모두 −78 dB 이하라 판정에는 영향이 없다. 값은 dBc, 가청 대역(≤20 kHz), 2.0 s 정착.

**정착 창 민감도.** 10 kHz 36행 × model/res20k/res_full × 정착 2.5 s·3.0 s = 216개 비교에서 최대 차는 **0.01 dB**이고 ±0.5 dB를 넘는 행은 없다(216개 중 9개가 +0.01 dB, 나머지 0.00). 즉 2.0 s 값은 창 길이에 흔들리지 않는 확정값으로 인용할 수 있다. 원본은 `evidence/alias-2.5s.json`, `evidence/alias-3.0s.json`이고 두 파일은 `evidence/measure_alias_floor_2.5s.py`·`measure_alias_floor_3.0s.py`로 생성했다.

### 4.1 YIN — 7.4 kHz가 새 실패 지점이다

Eco와 Normal은 대부분 소수점 둘째 자리까지 같아 한 열로 묶었다.

| 레이트 | 5 kHz Eco/Normal | 7.4 kHz Eco/Normal | 10 kHz Eco/Normal |
|---:|---:|---:|---:|
| 44 100 | −58.82 | **−47.94** | −55.38 |
| 48 000 | −57.03 | **−45.74** | −55.49 |
| 96 000 | −56.96 | **−45.72** | −55.50 |
| 192 000 | −68.90 | −58.12 | −58.50 |

| 레이트 | 5 kHz High | 7.4 kHz High | 10 kHz High |
|---:|---:|---:|---:|
| 44 100 | −79.18 | −70.62 | −65.27 |
| 48 000 | −81.23 | −71.12 | −68.73 |
| 96 000 | −80.49 | −71.07 | −68.67 |
| 192 000 | −79.14 | −71.04 | −68.72 |

7.4 kHz YIN Eco/Normal은 44.1/48/96 kHz에서 −45.7~−47.9 dB로, A안 채택 전 Normal 기본값에서는 T3에 14 dB 이상 모자랐다. 이제 High가 기본값이어서 신규 인스턴스는 통과하고, Eco/Normal을 직접 고를 때만 이 한계가 남는다. 192 kHz의 Eco/Normal은 −58.1 dB로 조금 낫다. High도 7.4 kHz에서 −70.6~−71.1 dB로, 10 kHz(−65.3~−68.7)보다는 낫지만 5 kHz(−79~−81)보다 9 dB 나쁘다.

### 4.2 YANG / BAL (Eco; High는 별도)

| 레이트 | YANG 5k | YANG 7.4k | YANG 10k | BAL 5k | BAL 7.4k | BAL 10k |
|---:|---:|---:|---:|---:|---:|---:|
| 44 100 | −71.47 | −65.27 | −57.64 | −63.85 | −53.25 | −61.60 |
| 48 000 | −75.81 | −68.12 | −63.04 | −61.18 | −51.22 | −61.33 |
| 96 000 | −75.76 | −68.20 | −63.16 | −61.17 | −51.20 | −61.33 |
| 192 000 | −101.18 | −90.64 | −83.32 | −72.91 | −63.30 | −64.36 |

YANG High는 10 kHz에서 −75.7~−76.4, BAL High는 7.4 kHz에서 −75.7~−76.2 dB다. BAL 7.4 kHz Eco(−51.2~−53.3)도 제품 기본값에서 T3에 7~9 dB 모자란다.

### 4.3 H32 게이트가 놓친 것

| 셀 | H32 | H256 | 오차 |
|---|---:|---:|---:|
| 44.1 kHz 10 kHz YIN High | −99.24 | −65.27 | 34 dB 낙관 |
| 44.1 kHz 7.4 kHz YIN High | −89.64 | −70.62 | 19 dB 낙관 |
| 96 kHz 7.4 kHz YIN High | −96.41 | −71.07 | 25 dB 낙관 |
| 192 kHz 7.4 kHz YIN Eco | −95.27 | −58.12 | 37 dB 낙관 |
| 192 kHz 5 kHz YIN Eco | −240.00 | −68.90 | 바닥값 |
| 44.1 kHz 5 kHz YIN Eco | −74.05 | −58.82 | 15 dB 낙관 |

H32는 High만의 문제가 아니다. 44.1 kHz Eco 5 kHz에서도 15 dB 낙관적이다. H32를 인용한 기존 문서·게이트 출력은 재측정 전까지 판정에 쓸 수 없다.

### 4.4 peak

YIN 5 kHz 0.88~0.91, 7.4 kHz 0.78~0.85, 10 kHz 0.70~0.74. YANG 10 kHz는 0.96~0.97로 1.0에 가깝다. 0.88 ceiling은 YANG 10 kHz에서 상시 작동하고, YIN 5 kHz에서도 걸린다. B2 prefilter는 YIN 10 kHz peak를 0.889, 7.4 kHz를 0.917로 올려 이 작동 구간을 넓힌다.

### 4.5 왜 4x에서는 필터로 못 고치나

지배 폴드 성분의 차수를 역산하면 접힘이 **비선형 소자 안에서** 일어난다는 것이 드러난다.

| 셀 (48 kHz) | 지배 peak | 차수 → 내부 192 kHz 폴드 |
|---|---|---|
| 7.4 kHz q0 | 7.0 kHz −49.2 / 7.8 kHz −49.0 dBc | H25 185 kHz → 7.0, H27 199.8 kHz → 7.8 |
| 10 kHz q0 | 14 kHz −59.5 / 6 kHz −59.6 dBc | H11 110 kHz, H13 130 kHz, H15 150 kHz |

48 kHz 호스트의 4x 내부 나이퀴스트는 96 kHz다. H11~H27은 그 위에서 생성되므로 접힌 뒤에는 다운샘플 필터가 되돌릴 수 없고, 프리필터로 이 차수를 지우면 드라이브 음색도 함께 사라진다. 16x(768 kHz)에서는 같은 차수가 내부 나이퀴스트(384 kHz) 아래에 남아 디시메이션에서 제거된다 — 7.4 kHz +25.4 dB, 10 kHz +13.2 dB가 그 결과다. **Eco/Normal 4x를 −60 dBc로 올리는 경로는 필터 조정이 아니라 내부 레이트 인상뿐이다.** B2가 2.5 dB에서 멈춘 것도 같은 이유다.

## 5. wet ceiling: 0.88 wide vs narrow

| 후보 | knee / range / 점근 | YANG 10 kHz hot (Eco/Normal) | YANG 5 kHz hot | 판정 |
|---|---|---:|---:|---|
| 0.88 wide (현재) | 0.80 / 0.08 / 0.88 | −63.04 / −63.17 | −75.81 / −75.76 | 유지 |
| 0.88 narrow | 0.861 / 0.019 / 0.88 | −56.90 / −56.94 | −64.93 / −64.87 | 기각 |

48 kHz, H256, 2.0 s 정착, 진폭 1.0, yang hot. narrow 바이너리 SHA `c0956b3a…`(wide 소스에서 두 상수만 변경), wide는 `9835f70a…`다. 원본은 `evidence/ceiling-wide.json`, `evidence/ceiling-narrow.json`이다. 44.1 kHz에서도 같은 방향이다 — wide 5 kHz −71.47/−71.98·10 kHz −57.64/−57.65, narrow −62.24/−62.28·−51.74/−51.74.

narrow는 뜨거운 YANG에서 **5.9~10.9 dB 나쁘다**. 종전 기각 사유였던 "peak가 1~2 % 높다"는 H256 정착에서 재현되지 않았다 — narrow peak는 wide보다 0.0000~0.0022 높을 뿐이고 두 후보 모두 0.906~0.965다. 따라서 narrow 기각 근거는 **별칭 차이 하나**이며, peak 수치를 기각 근거로 인용하면 안 된다. 0.88 wide의 대가는 5 kHz 압축이다 — 0.98 기준선 대비 peak 0.978 → 0.90 (Bal), 0.979 → 0.909 (YANG), 0.979 → 0.903 (YIN). 이 압축이 어떻게 들리는지는 **아직 아무도 듣지 않았다**(§8).

## 6. CPU (16x 비용)

전체 표는 `evidence/cpu-render.txt`. 단일 스레드 renderer, 1 kHz 톤, **yin 0.7 / yang 0.5(드라이브를 건 hot 조건)**, auto-gain off.

| 레이트 | Eco | Normal | High | High/Normal |
|---:|---:|---:|---:|---:|
| 48 kHz | 10.0 % | 10.1 % | **39.0 %** | 3.89x |
| 96 kHz | 10.3 % | 10.3 % | 39.2 % | 3.8x |
| 192 kHz | 20.4 % | 20.4 % | 39.9 % | 1.96x |

High는 내부 768 kHz 고정이라 hot 조건에서 호스트 레이트와 무관하게 한 코어의 약 39 %를 쓴다. 48 kHz에서 실시간 배율 2.56x.

**CPU는 매크로에 크게 의존한다.** 같은 빌드·48 kHz·High·20 s에서 yin/yang만 바꾸면 0/0 0.66 s(3.3 %), 0.5/0 5.29 s(26.5 %), 0.7/0.5 7.70 s(38.5 %), 1.0/1.0 7.78 s(38.9 %)다(`evidence/cpu-hot-macro-48k.txt`). 위 표의 39 %는 이 hot 조건의 값이고 지금도 재현된다. 중립(0/0)에서는 모든 티어가 10배 이상 싸다 — 30 s 렌더(`evidence/cpu-tiers-neutral-30s.txt`)에서 High는 44.1 kHz 3.0 %, 48 kHz 3.27 %, 96 kHz 3.57 %, 192 kHz 3.93 %, Eco/Normal은 0.9~1.2 %다.

따라서 T10의 "인스턴스당 ≤ 4 %"는 **중립 매크로에서만 성립**한다. 기본값이 High이므로, 드라이브를 건 실제 사용 경로의 38~39 %가 사용자 부담이다(§8.11).

## 7. 검증 게이트

| 게이트 | 결과 | 증거 |
|---|---|---|
| CTest | **12/12 통과** (19.29 s, 기본 High 재링크) | `YinYengPluginTests`, `YinYengEditorContractTests` 포함 |
| pluginval 1.0.4 strictness 10, VST3 | **SUCCESS** (21 블록) | `evidence/pluginval-10-vst3-default-high-final.log` |
| pluginval 1.0.4 strictness 10, AU | **SUCCESS** (21 블록) | `evidence/pluginval-10-au-default-high-final.log` |
| pluginval 1.0.4 strictness 10, VST3 (`x86_64`) | **SUCCESS** (21 블록) | `evidence/pluginval-10-vst3-x86_64-default-high-final.log` |
| pluginval 1.0.4 strictness 10, AU (`x86_64`) | **SUCCESS** (21 블록) | `evidence/pluginval-10-au-x86_64-default-high-final.log` |
| AQG `core` | **PASSED**, CTest 12/12 포함 (기본 High 재링크) | `evidence/aqg-core-default-high-final-report.md`, `.json`, `-junit.xml` |
| `auval -v aufx Yy01 EEFL` | **SUCCESS** — 단, 설치본 바이너리 | 아래 주의 |
| `quality` 단위 테스트 | **82/82 통과** (0.567 s, 2026-10-24 재실행) | `python3 -m unittest discover -s quality/tests -t quality` |

pluginval은 AU를 **빌드 산출물 경로에서 직접 스캔**해 1개를 찾았고, 테스트 블록 구성이 VST3와 동일하다. 단 GUI 테스트는 `--skip-gui-tests`로 제외했다.

**auval 주의.** `auval`은 경로를 받지 않고 시스템에 등록된 AU를 연다. 이번 실행이 검증한 것은 설치본(`17c25fc5…`)이고, 이번 재링크 빌드(`e433ae82…`)가 아니다. 설치본을 교체하지 않았으므로 이 줄을 이번 빌드의 증거로 쓰면 안 된다. 이번 빌드의 AU 증거는 pluginval 쪽이다.

### 바이너리

| 용도 | 산출물 | SHA256 |
|---|---|---|
| §3–6 측정 (기본값 변경 전) | `YinYengQualityRender` | `9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d` |
| 측정 빌드 | `VST3/YinYeng.vst3/Contents/MacOS/YinYeng` | `14befd59130a074197994454963a401cd33f783f437bb514c0010c85a2e7f754` |
| 측정 빌드 | `AU/YinYeng.component/Contents/MacOS/YinYeng` | `a4e5f2e811577d2b17ff17fdcc8f6fde01cc7bcff5d7ea466505f7c3e29f8db` |
| 기본 High 재링크 검증 | `YinYengQualityRender` | `a538288c58c91bdbaa7d240f7f70d3daa9c7989c380c94f55c7c878c68945c04` |
| 재링크 빌드 | `VST3/YinYeng.vst3/Contents/MacOS/YinYeng` | `fafd12773199f3a82fefe7c0e604fe6197fcaff6cc371d3a95599854f40b879f` |
| 재링크 빌드 | `AU/YinYeng.component/Contents/MacOS/YinYeng` | `e433ae826e1990790cfe675085da4becfbe700413dabf22c92dcfe77960de619` |

두 플러그인 바이너리는 모두 `x86_64 arm64` universal이며, 위 SHA256은 universal 파일 전체의 값이다. §3–6의 음질 수치는 기본값 변경 전 측정 빌드에서 나왔고, DSP 코드는 그 뒤 바뀌지 않았다. 이번 절의 CTest·pluginval·AQG는 기본 High를 포함해 재링크한 현재 산출물을 검증한다. pluginval `x86_64` 로그의 검증 경로는 `/tmp/yinyeng-16x-build/YinYeng_artefacts/Release/{VST3,AU}/`이고, 같은 실행에서 arm64 로그도 SUCCESS였다. GUI 테스트는 두 아키텍처 모두 `--skip-gui-tests`로 제외했다.

**아키텍처 간 렌더 차이.** 같은 universal `YinYengQualityRender`를 `vocal`, 48 kHz로 arm64와 `x86_64`에서 렌더하면 바이트 동일하지 않다. 최대 절대차 0.00110 (−59.20 dBFS peak), 차분 RMS −87.30 dBFS, 신호 RMS −11.14 dBFS 대비 −76.16 dB다. 첫 표본부터 값이 갈리므로 비트 단위 재현을 계약으로 삼을 수는 없지만, 들을 수 있는 수준의 차이는 아니다. 바이너리 동일성 검증은 아키텍처별 pluginval과 SHA256으로 하고, 렌더 비교는 허용 오차를 명시해야 한다.

## 8. 미수행·위험

1. **블라인드 청취 미실행.** 0.88 wide의 5 kHz 압축, 16x의 체감 차이는 이번 회차에서 듣지 않았다. "상용 완료"도 "톱티어"도 이 문서로 주장할 수 없다.
2. **7.4 kHz YIN Eco/Normal −45.7 dB — 직접 선택 시 T3 차단 요인.** A안 채택 전에는 Normal이 기본값이라 신규 인스턴스가 T3에 14 dB 이상 모자랐다. 지금은 기본값이 High이므로 신규 인스턴스는 통과하고, Eco/Normal을 명시적으로 고를 때만 이 한계가 남는다. 4x 경로 한계라 prefilter 차수 조정(B2)으로는 2.5 dB밖에 회복하지 못하고, 그 대가로 YIN 7.4 kHz peak가 0.802→0.917(10 kHz는 0.733→0.889)로 올라 0.88 ceiling 작동 구간이 넓어진다. 8x는 이번에 측정해 기각했다 — 7.4 kHz −58.08 dB(1.92 dB 부족), 10 kHz −58.53 dB(1.47 dB 부족), CPU 19.3 %. 남은 구조적 선택지는 비선형 소자만 중첩 16x로 감싸는 D안이며, 음색·청취·CPU 재측정 대상이다.
3. **192 kHz Eco/Normal −59.5 dB로 T3에 0.5 dB 미달** (§3.1). 종전의 "192 kHz 통과"는 철회한다.
4. **게이트 기본값이 아직 H32·4096이다.** `quality_order.py`를 기본 인자로 돌리면 이 문서가 철회한 −99/−89 같은 값이 그대로 나온다. H256·2 s로 바꾸려면 `YIN_HOT_REGRESSION_DB_BY_RATE`를 재기준화해야 한다. 현재 바는 44.1 −56.1 / 48 −56.2 / 96 −53.0 / 192 −60.4이고 새 측정은 −56.10 / −56.28 / −56.29 / −59.48이다. **192 kHz는 바를 0.92 dB 위반**하고, 44.1 kHz는 여유 0.00 dB, 48 kHz는 0.08 dB다. 네 레이트 전부 재기준화가 필요하다. 품질 툴링 오너 승인 없이 기본값을 바꾸지 않았다.
5. **티어 전환(T9)은 여전히 미완.** 48 kHz, 0.1 s 창, 15 ms 크로스페이드 기준 RMS 팽창이 최대 3.51 dB(10 kHz q2→q0), 7.4 kHz q0→q2는 3.02 dB다. 이는 등전력(cos/sin) 크로스페이드가 **상관된 두 경로**를 섞을 때 생기는 +3 dB 범프와 일치한다 — `equalPowerGains()`는 비상관 소스 전제다. 표본 불연속은 없다(step ratio ≤0.66). High로 올릴 때 첫 0.1 s 창의 별칭은 7.4 kHz에서 −42.0 dBc로 출발 티어 정착값 −45.7보다 3.7 dB 나쁘고, 0.5 s 안에 −70.9로 수렴한다. 즉 전환 자체가 새 결함을 만들지는 않지만 16x의 이점은 전환 후 약 0.5 s 뒤에 온다. 종전 "정착값보다 43 dB 나쁘다"는 잘못된 비교였다(철회).
6. **전대역 수치는 여전히 나쁘다.** 96 kHz 10 kHz YIN High의 광대역 잔차는 −52.3 dB다(가청 대역 −68.7). 20 kHz 위에 접히므로 이번 계약에서는 판정하지 않지만, 96 kHz로 업샘플링하는 후속 체인이나 20 kHz 이상을 쓰는 측정에는 영향을 준다.
7. **레이트 간 음색 일관성.** 같은 10 kHz 0 dBFS 톤의 H1이 48 kHz −4.61 dBFS, 96 kHz −6.39, 192 kHz −5.10으로 최대 1.8 dB 벌어진다. dry 경로는 세 레이트 모두 0.00 dB로 완전히 동일하므로 wet 경로의 문제다. 유력한 원인은 호스트 레이트를 따라 움직이는 드라이브 프리필터 차단(48 kHz 12 kHz, 96/192 kHz 16 kHz)과 0.88 ceiling의 상호작용이지만, 원인 확정과 수정은 청취·소유자 판단이 필요한 티어 A 작업이다.
8. **픽스처의 레이트 의존성은 측정 단위 오류였다.** `drumbus`/`snare`의 12–20 kHz 절대 대역 RMS는 96 kHz에서 약 3 dB, 192 kHz에서 약 6 dB 낮지만, 이는 같은 백색잡음 밀도를 더 많은 주파수 폭에 나눠 측정한 결과다. 고정 4096-표본 Welch 창으로 정규화한 스펙트럼 밀도는 세 레이트에서 `snare` 0.325 dB, `drumbus` 0.855 dB 안에 머문다(`evidence/fixture-spectrum-check.txt`). **픽스처 코드는 수정하지 않는다.** 다만 레이트마다 잡음 실현 자체는 달라지므로 파형·표본 단위 비교에는 쓰지 말고, 가청 대역 스펙트럼 밀도나 청취 비교에 쓴다.
9. **제품 pin 미갱신.** 16x는 `cmake/Platform.cmake`의 `EON_PLATFORM_REF "v0.1.6-yinyeng2"`에 들어 있지 않다. 현재 `/tmp/eon-platform-yinyeng16x`는 HEAD `2a37e33` + 미커밋 변경이다. 즉 **깨끗한 클론으로는 이 트리를 재빌드할 수 없다.** 태그·pin 갱신은 외부 저장소 push라 사용자 승인이 필요하다.
10. **호스트·배포 증거는 일부만 있다.** REAPER 7.79 arm64에서 canonical VST3의 로드·재생·PDC 53·드롭아웃 0을 확인했다(`docs/validation/2026-10-24-reaper-cpu-dropout/`). Ableton Live 12 로드와 UI 캡처는 미실행이다. 서명·공증은 Developer ID 인증서가 없어 차단됐고(`docs/validation/2026-10-24-packaging-signing/AUDIT.md`), `.pkg` 패키징·설치 검증도 미실행이다.
11. **기본값 High의 실제 부담은 hot 매크로의 38~39 %다.** 중립 매크로의 3.3 %만 보고 가볍다고 판단하면 안 된다. 두 인스턴스면 한 코어를 포화시킨다. 2인스턴스 실측은 아직 유효하지 않다 — 테스트 러너의 `TrackFX_AddByName` 인자가 인스턴스를 하나만 만들었다.

## 9. 결정 메모 — 7.4 kHz를 닫는 유일한 축은 내부 레이트다

48 kHz 호스트, YIN hot(yin=1.0), 진폭 1.0, H256·2 s 정착. 원본은 `evidence/alias-floor-current4x.json`(현재 빌드)과 `evidence/alias-floor-normal8x.json`(Normal을 3스테이지로 바꾼 실험 빌드, SHA `f74229c5…`, 미채택)이다.

| 내부 레이트 | 배율 | 7.4 kHz | 10 kHz | peak 7.4k/10k | CPU (1코어) |
|---:|---:|---:|---:|---:|---:|
| 192 kHz | 4x (현재 Eco/Normal) | **−45.73** | **−55.50** | .802 / .733 | 9.9 % |
| 384 kHz | 8x (실험) | **−58.08** | **−58.53** | .832 / .715 | 19.3 % |
| 768 kHz | 16x (현재 High) | **−71.12** | **−68.73** | .848 / .706 | 38.1 % |

배율을 두 배로 올릴 때마다 7.4 kHz는 약 12 dB, 10 kHz는 약 3~13 dB씩 내려간다. −60 dBc를 넘는 지점은 768 kHz 하나뿐이고, 8x는 7.4 kHz에서 1.92 dB, 10 kHz에서 1.47 dB 부족하다. 96 kHz·192 kHz에서도 같은 순서다 — 7.4 kHz는 384 kHz 내부에서 −57.9/−58.1 dB, 705.6~768 kHz에서 −70.6~−71.1 dB다. 192 kHz 호스트에서는 Normal 8x가 현재 4x와 **완전히 같다**(둘 다 1스테이지 2x, −58.10).

CPU는 §6과 같은 조건의 별도 실행이다(16x 38.1 %, §6은 39.0 %).

선택지와 비용:

| 안 | 결과 | 비용 | 계약 변경 | 상태 |
|---|---|---|---|---|
| A. High를 기본 티어로 | 7.4 kHz −71.1, T3 통과 | CPU 기본값 38.1 % | 공개 파라미터 **기본값** 변경 + 마이그레이션 문서 | **채택 (2026-10-24)** |
| B. Normal 8x | −58.1, T3 미달 | 19.3 % | 없음 | **측정 기각** |
| C. 8x + 2차 prefilter(B2) | 4x에서 +2.5 dB였으므로 8x에 그대로 더하면 ~−60.6(미측정) | 19.3 % | 드라이브 음색 변경 | **기각** — 4x에서 peak 0.802→0.917, 8x peak 미측정 |
| D. 비선형 소자만 16x(중첩 오버샘플) | 7.4 kHz −70 대 예상(16x와 같은 내부 접힘 모델) | 미측정(10~15 % 추정) | DSP 구조 변경(티어 A) | **미검증 프로젝트** |

A는 지금 상태에서 가장 작은 변경으로 T3를 만족시키지만, 신규 인스턴스의 CPU가 3.9배가 된다. D는 같은 별칭을 4x 비용으로 얻는 유일한 구조적 답이지만, 셰이퍼 앞뒤에 중첩 오버샘플러를 넣는 티어 A 작업이고 음색·레이턴시 재측정이 필요하다. B는 이번 측정으로 닫혔다.

**2026-10-24 결정: A안 채택.** 공개 `quality` 파라미터의 기본 인덱스를
Normal(1)에서 High(2)로 바꿨다. 신규 인스턴스는 High로 시작하고, 저장된
세션은 저장된 티어를 그대로 복원한다. Eco·Normal은 CPU를 위해 남겨 두되
T3를 만족하지 않는 티어임을 문서에 명시한다. CPU 38.1 %와 실제 DAW
드롭아웃은 T10에서 계속 별도 게이트다.

## 10. 재현

```bash
# 4개 레이트 정착 게이트 (가청 대역은 --max-alias-hz=20000)
for r in 44100 48000 96000 192000; do
  /tmp/venv/bin/python3 quality/quality_order.py \
    --renderer=/tmp/yinyeng-16x-build/YinYengQualityRender --sample-rate=$r \
    --max-alias-hz=20000 --harmonic-limit=256 --settle-seconds=2.0 --json
done

# 5/7.4/10 kHz x yin/yang/bal x 3티어 매트릭스 (108행, H256·정착)
/tmp/venv/bin/python3 docs/validation/2026-10-24-high-16x-alias/evidence/measure_alias_floor.py \
  /tmp/yinyeng-16x-build/YinYengQualityRender /tmp/alias-floor256.json 44100,48000,96000,192000

# 단일 프로브를 여러 renderer로 비교 (예: 48 kHz 7.4 kHz YIN, 후보 B2)
/tmp/venv/bin/python3 docs/validation/2026-10-24-high-16x-alias/evidence/probe_one.py \
  48000 7400 1.0 1 0 0,1 \
  AB=/tmp/yinyeng-ab-build-AB/YinYengQualityRender B2=/tmp/yinyeng-ab-build-B2/YinYengQualityRender

# 티어 전환 (별도 하네스, 48 kHz 0.1 s 창)
/tmp/venv/bin/python3 docs/validation/2026-10-24-high-16x-alias/evidence/analyze_transition3.py

# Universal pluginval (VST3/AU 각각)
arch -x86_64 /Users/sungha/.local/bin/pluginval --strictness-level 10 \
  --skip-gui-tests --validate /tmp/yinyeng-16x-build/YinYeng_artefacts/Release/VST3/YinYeng.vst3

# AQG core (adapter + CTest 포함)
PYTHONPATH=tools/audio-quality-gate/src /tmp/venv/bin/python3 -m aqg run \
  --config quality/aqg.toml --suite core \
  --build-dir /tmp/yinyeng-16x-build --report-dir /tmp/yy-quality-16x/aqg

# 픽스처 스펙트럼 밀도 확인
/tmp/venv/bin/python3 docs/validation/2026-10-24-high-16x-alias/evidence/fixture_spectrum_check.py \
  /tmp/yinyeng-16x-build/YinYengQualityRender
```

