# yin-hot alias ceiling, and the oversampler frequency ceiling nobody published

- 작성: 2026-10-24
- 대상 트리: `feat/ui-hardware-polish` @ `3f7a961` (미커밋 WIP 포함), Release / Ninja, WDF ON, drive ADAA2 off
- 측정 머신: Apple M1 Ultra, macOS 15.7.9
- 티어: **측정 전용** (Source 변경 없음). 후보 수정은 티어 A로 분리한다.

> **계측 주의 (2026-10-24 추가).** 이 문서의 절대값은 H128 스캔과 당시의 짧은 창으로 측정했다.
> H128과 H256은 0.15 dB 안에서 일치하지만, 창이 16x 기동 과도 안이면 High가 최대 30 dB
> 낙관적으로 읽힌다(`docs/validation/2026-10-24-high-16x-alias` §3.3). 이 문서의 DSP 근거
> (하프밴드 커널 통과대역)는 2차/4차 prefilter 실험과 일치하므로 유지한다. 절대값은 새
> 계측으로 다시 읽고, 여기서는 주파수 톱니와 커널 응답의 상대 관계만 인용한다.

## 1. 결론

1. **yin-hot alias 바닥(약 −57 dB)은 저역 통과 필터나 ADAA 차수로 내려가지 않는다.** 입력 주파수의 함수다.
   48 kHz에서 9.0 kHz → −61.1 dB, 9.5 kHz → **−52.5 dB**, 10 kHz → −57.6 dB, 11 kHz → −63.6 dB로 톱니 모양으로 움직인다.
   같은 톱니가 96 kHz(Normal/High 내부 8x)에서 하나도 움직이지 않는다.
2. **한 단계(2배) 깊이로는 이 바닥이 움직이지 않았다.** 48 kHz 9.5 kHz에서 내부 192→384 kHz가 소수점까지 같았다.
   다만 16x(768 kHz)에서는 7.4 kHz YIN이 −45.7 → −71.1 dB, 10 kHz가 −55.5 → −68.7 dB로 움직인다.
   "깊이는 원인이 아니다"는 일반 결론은 철회하고, **어느 배율에서 어느 폴드가 열리는지**의 문제로 다시 쓴다(아래 정정).
3. **원인은 오버샘플러 하프밴드 커널의 통과대역 가장자리다.** 커널 자체 응답을 직접 계산하면
   stage 0(71탭)은 호스트 11.3 kHz부터 −1 dB, 12 kHz −6.0 dB, 12.96 kHz −24 dB, 13.44 kHz −44 dB로 무너진다.
   이 사실은 `Oversampling.h` 주석의 "passband flat to 20.6 kHz"와 맞지 않으며 저장소 어디에도 기록되어 있지 않다.
4. **T3(−60 dB)는 "필터를 더 세게"로 달성할 수 없다.** 10 kHz 프로브가 통과대역 안에 있을 때만 −60 dB 아래로 간다.
   이번 회차에서 새 음질 변경은 **적용하지 않았다.** 근거는 §6.

## 2. 측정 프로토콜

```bash
# 지상 진실 (Blackman-Harris, harmonic_limit 128)
/usr/local/bin/python3 /tmp/yinyeng-bins/alias_truth.py \
  --renderer /tmp/q-gate/YinYengQualityRender \
  --rates 48000 --amps 0.8 --freqs 9000,9500,10000,10500,11000 \
  --tiers 0,1,2 --yin 1.0 --yang 0.0
```

yin=1, yang=0, 진폭 0.8, 10 kHz 근방 단일 톤. `aliasSum`은 2차 이상 고조파 중 차단 주파수 위로 접힌 성분의 에너지 합(dBc).

### 2.1 입력 주파수 vs alias 바닥

| 입력 (48 kHz) | Eco | Normal | High | High−Eco |
|---:|---:|---:|---:|---:|
| 9 000 Hz | −61.09 | −61.08 | −64.35 | −3.26 dB |
| 9 500 Hz | **−52.54** | **−52.54** | −60.42 | −7.88 dB |
| 10 000 Hz | −57.63 | −57.64 | −60.85 | −3.22 dB |
| 10 500 Hz | −56.64 | −56.64 | −64.07 | −7.43 dB |
| 11 000 Hz | −63.63 | −64.28 | −66.29 | −2.66 dB |

같은 조건에서 96 kHz 호스트(Normal/High는 내부 8x)는 **Eco −52.54 / Normal −52.54 / High −60.45**로 48 kHz Normal과 소수점 둘째 자리까지 같다.
9.5 kHz가 10 kHz보다 5 dB **나쁘다**. 이건 단일 톤 하나의 운에 따라 5 dB가 오르내린다는 뜻이고,
10 kHz 단일 프로브만으로는 이 바닥의 크기를 알 수 없다.

### 2.2 하프밴드 커널 자체 응답 (계산)

`Dsp/Oversampling.h`의 `HbTaps71`을 그대로 옮겨 커널 주파수 응답을 계산했다(비교용, 측정 아님).

| 커널 정규화 주파수 | 응답 | 48 kHz 호스트 기준 |
|---:|---:|---:|
| 0.215 | −0.00 dB | 10 320 Hz |
| 0.225 | −0.21 dB | 10 800 Hz |
| 0.230 | −0.57 dB | 11 040 Hz |
| 0.235 | −1.22 dB | 11 280 Hz |
| 0.250 | −6.02 dB | 12 000 Hz |
| 0.280 | −43.89 dB | 13 440 Hz |
| 0.300 | −79.16 dB | 14 400 Hz |

통과대역 가장자리는 **10.5–13 kHz 사이에 전부 들어 있다.** 현재 드라이브 프리필터 상한(16 kHz)도,
사용자가 기대하는 15 kHz 에어도 이 구간에서는 이미 깎여 있다.

## 3. 왜 ⇒ 오버샘플링 깊이가 답이 아닌가

커널 가장자리는 커널 정규화 주파수로 정의되므로, 호스트 레이트가 그대로면 스테이지를 늘려도 그대로다.
스테이지를 늘리면 고조파 주문(order)이 더 높은 곳에서 접히지만, **통과대역 가장자리는 오버샘플링 깊이에 대해 불변**이다.
실측이 그대로 보여준다 — 9.5 kHz에서 Eco(4x)와 Normal(4x)이 **소수점 둘째 자리까지 동일**하고,
96 kHz(Normal 내부 8x)에서도 동일하다. (바이트 단위 동일은 아니다 — 커널 탭이 달라 LSB가 흔들린다.)

> 참고: 44.1 kHz 호스트에서는 커널 가장자리가 더 낮아져(10.05 kHz부터 깎임) Low/Mid 자리의 하이햇·심벌이 더 어두워진다.
> 이번 회차는 48 kHz만 측정했으므로 이 항목은 **미수행**으로 남긴다.

## 4. 이미 측정한 게이트 값 (현 트리)

| 게이트 | 결과 |
|---|---|
| CTest (12개) | **12/12 통과** |
| AQG `core` | **PASSED** (`evidence/aqg-core-head.md`) |
| pluginval 1.0.4 strictness 10 (VST3 / AU) | **SUCCESS / SUCCESS** |
| `auval -v aufx Yy01 EEFL` | **AU VALIDATION SUCCEEDED** |
| `quality_order.py` 48 kHz 중앙값 | Eco −72.61 / Normal −72.60 / High −75.97 dB |
| `quality_order.py` yin-hot 최악 | q1 −56.49 dB (T3 −60 dB **MISS**) |
| sound-review 최악 HF 폴드 | yin Eco −56.50 / Normal −56.49 / High −59.78 dB |
| sound-review 최악 IMD | yin −37.42 dB, yang −40.08 dB, balanced −38.41 dB |
| 라우드니스 매칭 A/B 잔차 | 12행 전부 0.000000 dB |

전체 팩: `evidence/sound-review-head.md`, 원자료 `tone-sweep-head.csv`, `imd-head.csv`, `listening-match-head.csv`.

### 4.1 CPU (오프라인 30초 렌더, 1코어, 버퍼 제약 없음)

| 티어 | 실시간 배율 |
|---|---:|
| Eco | 10.7x |
| Normal | 10.7x |
| High | 5.4x |

Eco와 Normal이 **같은 비용**이다. 지금의 Eco/Normal 구분은 별칭이 아니라 "더 싼 필터"라는 해석이다.

## 5. 보고되지 않았던 두 가지

1. **4차 드라이브 프리필터의 대가.** 1 kHz에서 저차 고조파가 4.4–7.4 dB 줄었다 (H3 기준: 진폭 0.1에서 −76.17 → −80.60 dBFS).
   리포트는 10 kHz 대역 밖 수치만 기록했다. 청취 게이트 보류 사유에 이 사실이 빠져 있다.
2. **드라이브 리미터 보상의 레벨 의존성.** 게걸음(slope) 1 kHz 스윕에서 0.1–0.5 구간 기울기 0.999(편차 0.110 dB),
   0.5–0.9 구간 기울기 1.309(편차 0.793 dB). 뜨거운 신호에서는 입력 1 dB당 출력이 1.3 dB 오른다.
   1–6 kHz 평탄대 H1 표준편차는 뜨거울 때 0.62 dB, 중간에서 0.156 dB.

## 6. 새 음질 변경을 적용하지 않은 이유

후보를 다섯 가지 검토했고, 그중 넷은 이미 반증되었다.

| 후보 | 측정/산술 | 판정 |
|---|---|---|
| 드라이브 tanh ADAA-2 | 별칭 +0.47 dB, 대신 1 kHz 기본파 −0.39 dB (레벨 중립 계약 위반) | **기각** |
| 드라이브 프리필터 재배치(2차 + 이동) — 12 kHz에서 1% 에너지 기준 4차와 등가 | 3 kHz 레벨 변화가 −1 dB를 넘어 **프로브 10 kHz에서도 alias 5 dB 악화** | **기각** |
| 드라이브 프리필터 완전 제거 | 18/19 kHz 차이음 0.01411 → 0.01441로 악화, 12–15 kHz 잔차 악화 | **기각** |
| 오버샘플러 커널 개선(통과대역 < 12 kHz) | 레이턴시 수용 불가 — 192 kHz에서 +4 샘플(0.021 ms)이 다른 스테이지와 구분 불가 수준이고, 통과대역을 12 kHz 아래로 내리면 지연 보상까지 손대야 함 | **보류** |
| 16x(4스테이지) High | 구현·측정 완료(16x 회차). High만 10 kHz 44.1 +3.0 / 48·96·192 +10.2~10.3 dB, 7.4 kHz High −70.6~−71.1 dB. Eco/Normal은 소수점까지 불변 | **실험 빌드 채택 보류** (CPU 39 %/코어, §8) |

"필터를 하나 더 걸어 별칭을 줄인다"는 형태는 전부 같은 문제를 만난다 — 문제의 성분이 처리 대역 안에 있다.
이번 회차에서 별칭 개선 1 dB대를 사는 데 레벨 정합이나 10 kHz 미만 음색을 지불했다.

## 7. 제안 (결정용)

### 제안 A — Eco 티어 정직화 + 품질 선택 비용 예고 (티어 A/B)

Eco는 Normal과 비용이 같고(10.7x 대 10.7x) 별칭은 동일(9.5 kHz에서 동일). "Eco는 가볍다"는 사용자 기대만 남는다.
Eco를 삭제하거나 "4x 51탭"으로 정확히 표기하고, High가 2배 비싸다는 것을 UI 툴팁에 적는다.
측정으로 확인되었으므로 리스크가 가장 낮다.

### 제안 B — 오버샘플러 통과대역을 계측해 문서·게이트에 고정 (티어 D/E + 문서)

`Oversampling.h` 주석("passband flat to 20.6 kHz")이 실측과 다르다. 틀린 주석을 고치고,
최악 HF 폴드 게이트를 "10 kHz 단일"이 아니라 **주파수를 스캔하는 게이트**로 바꾼다.
9.5 kHz와 10 kHz 사이 5 dB 차이를 잡는 게이트만이 회귀를 볼 수 있다.
임계값 변경이므로 품질 툴링 오너 승인이 필요하다.

### 제안 C — 커널 재설계 (티어 D/A, 별도 브랜치)

통과대역 < 12 kHz · 저지역 > 60 dB를 만족하려면 탭 수를 3–5배 늘려야 하고 지연이 커진다.
"High"를 레이턴시 허용 티어로 재정의하면 성립하지만, 이는 공개 계약(보고 지연) 변경이다.

## 8. 미수행

- 44.1 / 88.2 / 176.4 kHz 호스트에서의 커널 가장자리 이동 측정
- 블라인드 청취
- 실제 곡素材(ffmpeg 소스) 신호에서의 체감 확인
- DAW 로드, CPU 소크, 서명·공증

## 9. 재현 명령

```bash
# 빌드
ln -sfn "$(pwd)" /tmp/yinyeng-src
cmake -S /tmp/yinyeng-src -B /tmp/q-gate -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DYINYENG_BUILD_PLUGIN=ON -DYINYENG_BUILD_TESTS=ON \
  -DYINYENG_BUILD_QUALITY_ADAPTER=ON -DYINYENG_ENABLE_WDF=ON
cmake --build /tmp/q-gate --parallel 8
ctest --test-dir /tmp/q-gate --output-on-failure

# 품질
cd /tmp/yinyeng-src && PYTHONPATH=tools/audio-quality-gate/src \
  python3 -m aqg run --config quality/aqg.toml --suite core \
  --build-dir /tmp/q-gate --report-dir /tmp/yy-quality/aqg-gate
cd quality && python3 quality_order.py --renderer /tmp/q-gate/YinYengQualityRender --sample-rate 48000
cd quality && python3 sound_review.py --renderer /tmp/q-gate/YinYengQualityRender \
  --output-dir /tmp/yy-quality/sound-review-gate --aqg-report /tmp/yy-quality/aqg-gate/report.md

# 플러그인 검증
pluginval --strictness-level 10 --skip-gui-tests /tmp/q-gate/YinYeng_artefacts/Release/VST3/YinYeng.vst3
pluginval --strictness-level 10 --skip-gui-tests /tmp/q-gate/YinYeng_artefacts/Release/AU/YinYeng.component
```
