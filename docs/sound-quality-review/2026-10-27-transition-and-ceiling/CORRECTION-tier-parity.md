# 2026-10-27 정정: 하네스 결함과 "+1.103 dB"의 재분해 (72 Hz → 티어 패리티)

## 1. 요약

T9 초기 보고서의 "매크로 on 7.4 kHz q0→q2 잔여 +1.103 dB (진폭 1.0)"은
**두 성분의 합**이었고, 그중 하나는 측정 도구 결함으로 생긴 결측이었다.

| 성분 | 초기 기록 | 정정 후 실측 |
| --- | --- | --- |
| 전환(스위치) 자체의 정착 레벨 잔여 | +1.103 dB 잔여로 오인 | **0.000 dB** (양방향·진폭 0.3/0.6/1.0 전부) |
| 정상상태 티어 갭 (Normal vs High) | "같은 티어 대조군 +0.014 dB"로 결측 | **−0.077 / −0.039 / +0.661 dB** @ 진폭 0.3/0.6/1.0 (96 kHz), **+0.703 dB** @ 48 kHz |
| 옛 홀드(hold-at-end) 방식의 과도 오염 | 잔여에 혼입 | 약 +0.44 dB분 — 현재(수신 경로 준비 전 페이드 정지) 방식에서 제거됨 |

## 2. 하네스 결함

임시 재측정 하네스 `tooling/t9_harness.cpp`의 64행:

```cpp
setParam("quality", static_cast<float>(fromQ));   // 결함: --quality 무시
```

`--switch-quality` 없이 `--quality 2 --quality` 렌더를 요청해도 초기 파라미터가
무조건 `fromQ`(기본 0)로 세팅됐다. 그 결과:

- "steady High" 렌더(`long_st.raw`)와 "steady Normal" 렌더(`long_st0.raw`)가
  **바이트 단위로 동일**했다(cmp 확인).
- "+0.661 dB 영구 래치" 가설(웜업 깊이·수렴 지연·gridBias 히스테리시스,
  최소제곱 고정 크로스페이드 등)은 모두 이 결측 위에 세운 것이었다 —
  스위치 렌더만 실제로 High였으므로 두 steady 렌 대비 +0.661 dB가
  "8초간 붕괴 없는 상수"로 보였던 것.

## 3. 결함 수정 후 재분해 (fixed harness, autoGain 기본 on)

- steady 갭: 96 kHz에서 진폭 0.3/0.6/1.0 → −0.077/−0.039/**+0.661 dB**.
  48 kHz에서도 +0.703 dB → 96 kHz 적응(drone 스테이지 축소) 문제가 아님.
- 스위치 렌더(0.68 s Normal → High)의 +1.0 s 정착 구간은 **무스위치 steady High와
  정확히 같은 레벨/파형**(잔여 0.000 dB), q2→q0도 대칭(−0.661 dB = 같은 steady 갭의
  반대 방향 측정).
- 출력 천장(0.98) 미개입: 정착 피크 0.82–0.85. LevelMatcher(τ 400/500 ms)는
  8 s 관측에서 완전 수렴 상태였으므로 갭은 매처의 미정규화가 아니다.

## 4. 재분류

- 티어 "전환" 위생(T9): **해소**. 정착 레벨 기준 전환은 완전 투과.
- 신규 별건 **"풀드라이브 티어 패리티"**: yin=1·진폭 1.0(디지털 풀스케일 사인)에서
  Normal 대비 High가 +0.66~0.70 dB 뜨겁다. 낮은 드라이브(≤0.6)에서는 ≤0.08 dB로
  실용상 문제없다. 니 근처의 티어별 divergence로, 크로스페이드·프라이밍 경로가
  아니라 코어 비선형+보정 체인의 티어 간 정상 응답 차이이다.

### 재현

```sh
# evidence 디렉터리에서 실행 — build_t9h.sh <build-dir> <repo-루트> <out>
bash tooling/build_t9h.sh /tmp/yinyeng-rel "$(cd ../../.. && pwd)" /tmp/t9h6
/tmp/t9h6 --output /tmp/stN.raw --frequency 7400 --amplitude 1.0 --yin 1 --yang 0 \
    --samples 262144 --block 64 --quality 0
/tmp/t9h6 --output /tmp/stH.raw --frequency 7400 --amplitude 1.0 --yin 1 --yang 0 \
    --samples 262144 --block 64 --quality 2
/tmp/t9h6 --output /tmp/sw.raw  --frequency 7400 --amplitude 1.0 --yin 1 --yang 0 \
    --samples 262144 --block 64 --switch 65536 --switch-quality --from-quality 0 --to-quality 2
# 정착(+1.0 s, 50 ms 창) RMS: stN vs stH = +0.661 dB(티어 갭), sw vs stH = 0.000 dB(전환 잔여)
```

주의: `--switch-quality` 없이 쓸 때는 `--quality`가 적용된다(결함 수정).
수정 전 하네스에서 같은 명령은 전부 q0으로 렌더된다.
