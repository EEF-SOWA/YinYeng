# Harmonic Engine V2 Implementation Plan

## Overview

현재 매크로와 프리셋 계약을 유지하면서 측정 가능한 작은 단계로 회로 기반
YANG과 동적 하모닉 응답을 추가한다. 각 단계는 독립적으로 되돌릴 수 있고,
테스트 게이트를 통과해야 다음 단계로 이동한다.

## Prerequisites

- ampersand가 없는 out-of-tree build 경로 사용.
- 현재 DSP/프리셋 테스트 기준선 저장.
- 외부 dependency는 commit hash와 라이선스를 고정.
- 실제 청취 평가는 빌드/수치 테스트와 별도 기록.

## Phase Summary

| Phase | 내용 | 결과물 |
|---|---|---|
| 1 | 기준선과 세부 측정 고정 | 회귀 테스트 및 측정 계약 |
| 2 | WDF YANG prototype | 회로 기반 even residual |
| 3 | transient dynamic harmonics | 어택/서스테인 반응 개선 |
| 4 | frequency-dependent split | 선택적 대역별 배음 제어 |
| 5 | triode reference and neural gate | 7-a/7-b 채택 결정 |

---

## Phase 1: Measurement Contract

### Objective

튜닝 전후를 수치로 비교할 수 있도록 현재 배음 분리, 레벨 의존성, 무음/DC,
샘플레이트 동작을 회귀 테스트로 고정한다.

### Tasks

- [x] YIN/YANG 배음 분리의 절대 최소값 테스트 유지·확인.
- [x] 낮은/중간/높은 입력에서 distortion growth가 bounded이고 단조적인지 확인.
- [x] transient와 sustain 구간의 residual density를 각각 측정.
- [x] 기준 빌드와 테스트 결과를 PROGRESS.md에 기록.

### Success Criteria

- DSP test 4/4 통과.
- 새 테스트는 기존 구현에서 통과하면서 유의미한 회귀를 감지.
- 오디오 callback 계약 변경 없음.

### Files Likely Affected

- `Tests/DSPTests.cpp`
- `docs/harmonic-engine-v2/PROGRESS.md`

---

## Phase 2: WDF YANG Prototype

### Objective

single-diode RC WDF에서 얻은 비대칭 residual을 YANG 경로에 제한적으로 혼합한다.

### Tasks

- [x] chowdsp_wdf dependency를 고정 commit으로 연결.
- [x] prepare/reset 가능한 무할당 `AnalogEvenStage` 구현.
- [x] 기존 polynomial even residual과 WDF residual을 안정적으로 혼합.
- [x] 무음, DC, 유한값, 샘플레이트, even/odd separation 테스트.
- [x] 기존 프리셋 identity와 loudness 회귀 확인.

### Success Criteria

- YANG이 digital silence에서 출력을 만들지 않음.
- YANG-only에서 even harmonic dominance 유지.
- 모든 preset render가 finite이고 safety bound 안에 있음.
- Release DSP test 전부 통과.

### Files Likely Affected

- `CMakeLists.txt`
- `Source/DSP/AnalogEvenStage.*`
- `Source/DSP/HarmonicEngine.*`
- `Tests/DSPTests.cpp`

---

## Phase 3: Transient Dynamic Harmonics

### Objective

기존 fast/slow envelope를 이용해 attack와 sustain의 harmonic density를 분리 제어한다.

### Tasks

- [x] transient ratio를 level-normalized 값으로 변경.
- [x] attack attenuation과 sustain density 상한 정의.
- [x] sample-rate invariant envelope 테스트 추가.
- [x] drum fixture에서 pumping 및 peak 회귀 측정.

### Success Criteria

- attack는 원 신호 peak의 85% 이상 유지.
- sustain residual은 dry보다 증가.
- 44.1/48/96/192 kHz에서 시간 응답 편차 허용 범위 이내.

---

## Phase 4: Frequency-Dependent Harmonic Split

### Objective

저역 보호를 2-band complement split으로 확장해 대역별 하모닉 밀도를 제어한다.

### Tasks

- [ ] crossover 구조와 위상/지연 계약 결정.
- [ ] dry reconstruction null test 추가.
- [ ] 대역별 macro mapping 구현.
- [ ] alias/CPU/latency 측정.

### Success Criteria

- macros=0에서 재구성 오차가 테스트 허용 범위 이내.
- 기존 latency contract 변화 없음 또는 명시적 migration.
- 저역 residual이 presence residual의 65% 미만 유지.

---

## Phase 5: Triode Reference and Neural Gate

### Objective

7-a 상태공간 모델을 오프라인 reference로 만들고, 7-b RTNeural을 제품 코드에
넣을 가치가 있는지 증거로 판단한다.

### Tasks

- [ ] 단순 triode equation과 parameter source 확정.
- [ ] bounded Newton offline reference 및 convergence report 작성.
- [ ] SPICE/reference fixture 생성.
- [ ] small LSTM/GRU 학습 및 error/CPU 비교.
- [ ] physical, neural, 또는 생략 ADR 작성.

### Success Criteria

- reference test corpus와 재현 가능한 생성 절차 존재.
- 최대 반복/추론 CPU가 명시됨.
- 모델 파일 provenance와 라이선스가 명시됨.
- 채택 결정 전 product audio callback에 neural runtime을 넣지 않음.

## Post-Implementation

- [ ] 전체 Release build와 CTest.
- [ ] pluginval/auval.
- [ ] UI/Standalone smoke.
- [ ] 실제 DAW A/B 청취 기록.
- [ ] THD/alias sweep 및 CPU benchmark.

## Notes

- WDF와 triode/neural은 같은 목표를 경쟁한다. WDF 결과가 충분하면 Phase 5의
  제품 통합은 생략할 수 있다.
- UI와 공개 파라미터는 이 계획의 범위 밖이며 기존 계약을 유지한다.
