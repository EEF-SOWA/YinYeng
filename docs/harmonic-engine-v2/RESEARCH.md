# Harmonic Engine V2 Research

## Overview

YinYeng의 두 매크로 계약(YIN=홀수, YANG=짝수)을 유지하면서 현재 다항식
waveshaper에 동적 응답과 회로 기반 비선형성을 추가한다. 목표는 배음량을 단순히
늘리는 것이 아니라 입력 레벨과 시간 변화에 따라 더 자연스럽게 움직이는 포화이다.

## Evidence Baseline

- 현재 HarmonicEngine은 bounded tanh 입력 뒤 Chebyshev T3/T5와 2차/4차 residual을
  사용한다.
- DSP 기준 빌드에서 2026-09-02 CTest 4/4 통과.
- 220 Hz 측정에서 Odd Ritual은 odd -2.78 dB / even -26.03 dB,
  Even Bloom은 odd -23.56 dB / even -6.07 dB.
- 실제 DAW 청취, pluginval, auval, 전체 THD/alias sweep은 별도 증거다.

## Approach Options

### A. WDF diode stage

chowdsp_wdf의 정적 템플릿 API로 RC + diode 비선형 회로를 구성한다.

- 장점: 헤더 전용, C++14 이상, 명시적 회로 파라미터, 샘플 처리 중 무할당.
- 라이선스: BSD-3-Clause.
- 재현성: upstream main 대신 확인된 commit
  `43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`를 고정한다.
- 리스크: 새 clone에서 네트워크 fetch 필요, 출력 스케일/DC/CPU 검증 필요.

### B. Simplified triode state-space model

상태 수를 제한한 관단 모델과 bounded Newton iteration을 사용한다.

- 장점: 물리 파라미터와 동작점 제어 가능.
- 리스크: 수렴 실패, 샘플레이트 민감도, 반복 횟수에 따른 CPU 변동.
- 안전 조건: warm start, 고정 반복 상한, 유한값 검사, 실패 시 기존 shaper로 fallback.

### C. RTNeural model

RTNeural의 compile-time model을 사용해 준비 단계에서 가중치를 읽고 오디오
콜백에서는 고정 구조 추론만 수행한다.

- 확인된 upstream commit: `95c3c0f987a6fe903e7eec71e797405dbed7caf7`.
- 라이선스: BSD-3-Clause.
- 장점: LSTM/GRU/Conv1D 지원, 실시간 오디오 추론을 목표로 설계됨.
- 리스크: 학습/검증 데이터와 모델 배포 계약이 없으면 구현이 사운드 개선을
  보장하지 않는다.

## Recommended Approach

1. 현재 엔진의 회귀·배음 측정을 고정한다.
2. WDF single-diode stage를 YANG residual의 일부로 제한적으로 혼합한다.
3. transient control을 기존 fast/slow envelope에서 명시적 density 제어로 확장한다.
4. 대역 분할은 앞 단계의 청취/측정 이득이 확인된 뒤 진행한다.
5. 상태공간 triode는 오프라인 reference model로 먼저 검증한다.
6. RTNeural은 동일 reference를 충분히 근사하는 학습 데이터가 확보된 경우에만
   제품 경로 후보로 승격한다.

## Integration Points

- `Source/DSP/HarmonicEngine.*`: WDF stage와 residual 혼합.
- `Source/DSP/YinYengDSP.*`: transient density와 저역 보호.
- `CMakeLists.txt`: 고정 commit dependency 및 DSP test 연결.
- `Tests/DSPTests.cpp`: 무음/DC/유한값/매크로 분리/샘플레이트 불변성.
- `Tests/PresetRenderTests.cpp`: 프리셋 identity, loudness, harmonic discipline.

## Real-Time Contract

- process callback에서 allocation, lock, file/network I/O 금지.
- 반복 알고리즘은 고정 상한을 가져야 한다.
- 모든 recursive state는 prepare/reset에서 초기화한다.
- NaN/Inf 입력은 상태에 들어가기 전에 차단한다.
- yin/yang 0~1, 기존 파라미터 ID, 24 factory presets 유지.

## Decision Gates

- WDF 채택: 기존 YANG 분리를 유지하며 CPU/alias/DC 회귀가 없어야 한다.
- triode 채택: reference 대비 오차와 최대 반복 비용이 수치로 확인되어야 한다.
- RTNeural 채택: 데이터 출처/라이선스, 모델 크기, worst-case CPU, deterministic
  loading이 확정되어야 한다.

## References

- chowdsp_wdf repository and README: https://github.com/Chowdhury-DSP/chowdsp_wdf
- chowdsp_wdf paper: https://arxiv.org/abs/2210.12554
- RTNeural repository and README: https://github.com/jatinchowdhury18/RTNeural
- RTNeural paper: https://arxiv.org/abs/2106.03037
- Zhang and Smith, cascaded vacuum tube WDF: https://www.dafx.de/paper-archive/2018/papers/DAFx2018_paper_41.pdf
