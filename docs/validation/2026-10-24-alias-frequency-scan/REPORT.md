# Alias 주파수 스캔 (2026-10-24)

- 브랜치: `feat/quality-upgrade-scan-gate` (base `3f7a961`)
- 도구: `quality/alias_scan.py` (티어 E, report-only)
- 대상 바이너리: `/tmp/q-gate/YinYengQualityRender` (기존 빌드 읽기 전용 사용)
- 근거 JSON: [q-gate-2026-10-24.json](../../../quality/alias_scan/reference/q-gate-2026-10-24.json)
- 원본 표: [measurements-q-gate.md](measurements-q-gate.md)

## 왜 이 스캔이 필요한가

공식 게이트(`aqg.toml`의 alias 규칙)는 probe 주파수의 **단일 bin**만 보고, harmonic_limit이 32다.
yin 계열 보이싱의 alias 바닥은 입력 주파수에 따라 크게 흔들리는데, 단일 bin + order 32 조합은
그 흔들림을 구조적으로 볼 수 없다. 이 보고서는 그 흔들림을 **측정해서 기록만** 한다.
게이트 임계값은 바꾸지 않았고 기본 코어 스위트도 건드리지 않았다.

## 측정 조건

| 항목 | 값 |
|---|---|
| 창 함수 | 4-term Blackman-Harris (periodic) |
| harmonic_limit | 128 (공식 게이트는 32) |
| guard | +/- 60 Hz |
| 본문 길이 | 1.0 s (정수 주기 아님, 워밍업 0.5 s 뒤) |
| 주파수 | 8.5 ~ 11.5 kHz, 0.5 kHz 간격 (7점) |
| 샘플레이트 | 44100 / 48000 / 96000 Hz |
| 티어 | Eco / Normal / High |
| 보이싱 | yin-hot (yin 1.0, yang 0.0), balanced (yin 0.7, yang 0.5) |
| 진폭 | 0.8 / 0.4 |
| 총 행 수 | 252 |

값은 모두 **H1 대비 dBc**이고, 음수가 더 깨끗하다. `alias_sum_dbc`는 예측된 fold 성분의
에너지 합(`sum(m^2)`)을 `H1^2`으로 나눈 값이다. `max_spur_dbc`는 예측 여부와 무관하게
하모닉 그리드 밖에서 가장 큰 단일 성분이다.

## 최악 측정점

| 항목 | 보이싱 | 진폭 | 주파수 | 레이트 | 티어 | 값 |
|---|---|---:|---:|---:|---|---:|
| alias_sum_dbc 최악 | yin-hot | 0.8 | 11 kHz | 44100 | Normal | **-48.71 dBc** |
| 같은 지점 Eco | yin-hot | 0.8 | 11 kHz | 44100 | Eco | -48.75 dBc |
| 같은 지점 High | yin-hot | 0.8 | 11 kHz | 44100 | High | -53.07 dBc |
| max_spur_dbc 최악 | yin-hot | 0.8 | 11 kHz | 44100 | Normal | **-51.85 dBc** @ 10600 Hz |

차상위 최악은 9.5 kHz / 48000 Hz / Normal -51.01 dBc, 96000 Hz / Eco -51.02 dBc다.
전체 252행 중앙값은 -68.71 dBc, 최소(가장 깨끗) -84.37 dBc다.
최악값과 중앙값은 다른 통계이므로 같은 표에 섞지 않는다.

balanced 보이싱의 alias_sum 최악은 11 kHz / 44100 Hz / Normal -53.40 dBc다.

## 주파수 톱니 (yin-hot, amp 0.8, High)

| 레이트 | 최악 주파수 | 최악 dBc | 최선 주파수 | 최선 dBc | 스윙 |
|---:|---:|---:|---:|---:|---:|
| 44100 | 11 kHz | -53.07 | 11.5 kHz | -72.74 | 19.67 dB |
| 48000 | 9.5 kHz | -58.88 | 11.5 kHz | -72.81 | 13.93 dB |
| 96000 | 9.5 kHz | -58.89 | 11.5 kHz | -72.72 | 13.83 dB |

같은 보이싱·같은 티어에서 입력 주파수만 0.5 ~ 3 kHz 옮겨도 14 ~ 20 dB가 움직인다.
이것이 단일 bin 게이트가 놓치는 폭이다. 시리즈별 스윙은 7.47 dB(balanced 0.4 / 96k / High)에서
19.68 dB까지 분포한다.

## 제안 임계값 (승인 필요, 강제 아님)

- 지표: `alias_sum_dbc`
- 기준점: 측정 최악값 -49.7 dBc (제안 여유 1.0 dB 적용 전 참조값)
- **제안 임계값: -50.7 dBc**
- 현재 위반: 2건 (위의 11 kHz / 44100 Hz Eco·Normal 두 행)
- `enforced = false`, `report_only = true`

이 임계값은 아직 어디에도 강제되지 않는다. `quality/aqg.toml`과 기본 코어 스위트는 그대로다.
AGENTS.md와 CODE_REVIEW.md 5.5 / 6.4에 따라 **품질 툴링 오너(CODEOWNERS `/quality/` @seeeungha)
승인 없이는 어떤 게이트에서도 강제할 수 없다.**

## oracle 대조 (중요)

탐색용 참조 구현 `/tmp/yinyeng-bins/alias_truth.py`의 `analyse()`와 27개 지점을 대조했다.
**이 스캔의 fold 모델과 oracle의 fold 모델은 서로 같다.** 각 계산 지점에서 다음이 확인됐다.

- fold 개수 동일 (48000 Hz / 9.5 kHz: 양쪽 38개)
- 스펙트럼 최대 차이 0.000e+00
- H1 절대값 동일 (0.703344)
- 에너지 합 동일 (3.918284e-06)

그런데도 oracle 공개값이 이 스캔보다 더 깨끗하게 읽힌다. 원인은 oracle의 마지막 나눗셈 한 줄이다.

```python
# oracle (alias_truth.py:75)
alias_db = 10 * math.log10(max(alias_energy, 1e-30) / max(h1, 1e-30))
# 이 스캔
alias_sum_dbc = 10 * math.log10(sum(m * m) / h1 ** 2)
```

`alias_energy`는 **크기 제곱의 합**이다. 그 합을 `h1`(크기)로 나누면 단위가 맞지 않는다.
분모는 `h1 ** 2`여야 한다. oracle 값을 `H1^2`으로 다시 계산하면 27개 지점 전부에서
이 스캔과 **0.01 dB 이내로 일치**한다.

| 샘플레이트 | 티어 | f0 (Hz) | oracle 공개값 | 이 스캔 | oracle 에너지 재계산 |
|---|---|---:|---:|---:|---:|
| 44100 | Normal | 11000 | -49.65 | -48.71 | -48.71 |
| 44100 | High | 9500 | -64.97 | -63.43 | -63.43 |
| 48000 | Normal | 9500 | -52.54 | -51.01 | -51.01 |
| 96000 | Eco | 9500 | -52.54 | -51.01 | -51.01 |
| 96000 | High | 11000 | -71.37 | -70.41 | -70.41 |

(27개 지점 전체는 `measurements-q-gate.md`에 있다. 전 지점 불일치 0건.)

즉 이 스캔의 값이 oracle 공개값보다 **H1 레벨만큼**(이 지점들에서 약 1.9 ~ 3.1 dB) 크게 읽히는 것은
측정 오차가 아니라 oracle의 분모 규약 차이다. 이 보고서는 oracle 공개값을 인용하지 않고,
oracle이 계산한 에너지를 올바른 분모로 재계산한 값과 대조한다.
회귀 방지를 위해 `test_sum_uses_magnitude_squared_not_magnitude`가 알려진 -40 dBc 스퍼를
절대 레벨로 검사한다.

## fold 모델의 한계

- **짝수 산물 blind spot**: fold 모델은 probe 하모닉 근처로 떨어지는 fold를 제외한다.
  yin-only 렌더의 짝수 산물은 아래 표처럼 무시할 수준이지만, balanced 렌더에서는 그렇지 않다.
  balanced 행은 `alias_sum_dbc`가 아니라 `max_spur_dbc`로 읽어야 한다.

| 지점 | yin-only 짝수 하모닉 | balanced 짝수 하모닉 |
|---|---:|---:|
| 44100 / High / 11 kHz | -119.7 dBc | -40.6 dBc |
| 48000 / Normal / 9.5 kHz | -180.2 dBc | -31.5 dBc |
| 96000 / Eco / 11.5 kHz | -185.6 dBc | -36.8 dBc |
| 44100 / Eco / 8.5 kHz | -113.4 dBc | -30.2 dBc |

- order 6 fold(6 kHz)는 -133 ~ -194 dBc로 측정됐다. 이 지점에서는 짝수 모델이 사실상 비어 있다는 뜻이다.

## 재현성

| 점검 | 결과 |
|---|---|
| 같은 지점 3회 렌더 (6점) | 산포 **0.00 dB** (완전 결정적) |
| 워밍업 0.5 s vs 1.0 s (7점) | 차이 **<= 0.01 dB** |
| 창 오프셋 -4096 ~ +4096 샘플 (5점) | alias_sum 산포 **0.18 ~ 0.71 dB** |

창 오프셋 민감도는 정수 주기 창을 쓰지 않기 때문에 생기는 값이다. Eco/Normal 행은 137 샘플
이내 오프셋에서 값이 변하지 않았다.

## 관찰 (결함 주장 아님)

- High 티어의 fluctuation 잔여가 Eco/Normal보다 한 단계 더 미세하다. 44.1 kHz / 11 kHz에서
  Eco/Normal은 o17/o15가 -51.9 dBc, High는 o31/o33이 -56.1 dBc로 나타난다.
- Eco/Normal 차이는 0.04 ~ 0.65 dB로 매우 작다. 위 표의 최악값 두 행이 Eco와 Normal에 걸쳐
  있는 이유이기도 하다.

## 미수행

- `quality/aqg.toml` 임계값 변경 - 이번 작업 범위 밖이며 오너 승인 대상이다.
- 기본 코어 스위트(Ctest 12개) 재실행 - DSP 코드를 건드리지 않아 수행하지 않았다.
- pluginval / auval - 이 작업은 순수 측정 도구 추가로 플러그인 바이너리를 바꾸지 않았다.
- 192 kHz, 4x 업샘플링 조건 - 지정된 범위(44.1/48/96 kHz) 밖이다.
- A/B 청취 판정 - 별도 청취 게이트다.
- yang-only 렌더 스캔 - 이번 스캔은 yin-hot과 balanced 두 보이싱만 다룬다.
