# BRIEFING — 2026-09-18 — 배음 품질 개선: 드라이브 도메인 ADAA-1 + 2차 프리필터 + plate LP

세션 목표: "adda 랑 dsp 알고리즘 개선해서 배음퀄리티 올려". 측정 기반으로 채택/기각을 결정.

## 채택된 변경 (전부 측정으로 검증)

### 1. 드라이브 tanh에 ADAA-1 — 가장 큰 개선

기존에는 잔차 다항식(`0.75t³+0.25t⁵` 등)에만 ADAA-1이 적용되고, 그 입력인
`tanh(k·x)` 자체는 직접 평가돼 앨리어싱을 그대로 생성했다. tanh의 부정적분
`ln cosh t`(overflow-safe 형태 `|t| - ln2 + log1p(e^{-2|t|})`)로 구간 평균을
계산해 `xOdd`/`xEven`/`circuitDrive` 세 드라이브 모두에 적용.

- `HarmonicEngine.cpp`: `adaaLogCosh`, `driveTanh` 람다, `AdaaPair`에
  `driveOdd/driveEven/driveCircuit` 상태 추가
- 오프 상태에서도 `lastInput`을 추적해 재활성화 시 stale history 없음

### 2. harmonicDriveLowpass 1극 → 2극 Butterworth

`YinYengDSP.cpp` `butterworthLowpass()` (RBJ biquad, Q=1/√2), transposed DF-II.
스톱밴드 기울기 6→12 dB/oct로 Nyquist 근처 에너지가 셰이퍼로 접히는 양 감소.
컷오프 정책(`harmonicDriveCutoff`)은 그대로 — base-rate 13.5kHz, 호스트 레이트에
따라 최대 18kHz, 오버샘플 경로는 최소값 유지.

### 3. plate/transformer 로우패스 (잔차 전용)

`plateLowpass` 1극 필터를 잔차 경로에 추가 (컷오프 = drive cutoff × 1.5).
실제 plate/출력 트랜스 체인의 대역폭 제한을 모사; dry 경로와 디지털 무음은
무영향. `analogFinish` 이후, sag 이전에 위치.

## ADAA-2 — 재구현 후 채택 (사용자 요청)

첫 구현은 실패(±수천 스파이크)였으나, 근본 원인을 해결한 재구현으로 채택:

### 첫 구현의 실패 원인

- **방향 전환 오버슈트**: 사인 피크에서 xOdd 시퀀스가 감속→반전할 때
  `|x₂-x₀|`(2샘플 스팬)→0이 되면서 외부 분할차분이 발산
- **준퇴별 스텝 증폭**: step≈2e-6에서 내부 분할차분의 float 오차가
  1/step으로 증폭 → 출력 ±수천

### 성공한 재구현 (`antialiasResidual`)

1. **double 정밀도**: 3점 스텐실의 상태(x0,x1)와 전체 계산을 double로 —
   조건화 문제 자체를 크게 완화
2. **turning-point 폴백**: `|x₂-x₀| < 1e-4` 또는 내부 스텝 < 1e-6이면
   ADAA-1 값 사용 (해당 구간에서는 ADAA-1도 충분히 정확)
3. **출력 바운드**: 잔차는 |r|≤2로 유계이므로 |추정|>2.5는 수치 오류로
   정의됨 → ADAA-1 폴백. 이 바운드가 스파이크의 최종 안전장치
4. ADAA-1 값은 항상 계산해 폴백으로 보유

적용 범위: 홀/짝 다항식 잔차만 (tanh 드라이브와 triode는 ln cosh의
2차 부정적분이 초등함수가 아니므로 ADAA-1 유지). `setAdaa2Enabled`로
토글 가능(기본 on).

### 측정 결과

| 지표 | baseline | ADAA-1 only | +ADAA-2 |
| --- | --- | --- | --- |
| Processor alias (21k fold, 9k@48k) | 0.00667 | 0.00361 | **0.00220 (-67%)** |
| Engine fold bin | — | 0.00880 | 0.00491 (-44%) |
| max divergence vs ADAA-1 | — | — | 0.069 (스파이크 없음) |
| 18/19kHz IMD | 0.0197 | 0.0185 | 0.0178 (-10%) |

### 테스트 계약 변경

- `testAdaa2LowersInharmonicFloor` 신규: fold bin 감소 + pointwise
  스파이크 바운드 assertion
- analog finish damping assertion: 9k 기본파 bin → 18k 해시 bin으로
  수정. 기본파 bin은 dry가 지배하고 잔차 기본파 성분이 dry와 위상
  상쇄라 damping 시 상쇄가 풀려 bin이 오를 수 있음(기존 assertion은
  우연히 성립하던 프록시). 18k 해시에서 -65% damping 측정됨.

## 측정 결과 요약 (DSPTests, 9kHz @ 48kHz)

| 지표 | baseline | 최종 | 변화 |
| --- | --- | --- | --- |
| folded alias (ADAA on) | 0.00667 | **0.00220** | **-67%** |
| folded alias (ADAA off) | 0.00461 | 0.00458 | -1% |
| 18/19kHz IMD ratio | 0.0197 | 0.0178 | -10% |
| finish hash 18k damping | — | 0.0131→0.0046 | -65% |

ctest 9/9 통과. Yin odd / Yang even 계약, 무음 계약, 스테레오 확산 모두 유지.

## 남은 후보 (다음 세션)

- WDF 회로 잔차 자체의 앨리어싱 (입력만 ADAA됨, solver 출력은 직접 평가)
- tanh 드라이브의 ADAA-2 — ln cosh의 2차 부정적분이 초등함수가 아니라
  근사식 필요 (현재 ADAA-1)
- REAPER 청감 게이트 (`reaper/LISTENING_PROTOCOL.md`) — 측정 개선이
  실제 음질 개선인지 확인하는 최종 단계
- pluginval / auval 검증 미실시
- 오버샘플러 IIR → FIR Equiripple 하프밴드 (레이턴시 변경 — 신중 검토 필요)
