# Audio Quality Gate MVP Implementation

## Overview

전체 [장기 계획](IMPLEMENTATION_PLAN.md) 중 Phase 0~3을 이번 작업 범위로 한다. 결과는
workspace 내부에 있지만 자체 `pyproject.toml`을 가진 독립 package이며 YinYeng import를
금지한다.

## Prerequisites

- Python 3.11+
- CMake 3.22+
- ampersand가 없는 out-of-tree build directory
- 기존 dirty worktree 보존

## Phase Summary

| Phase | 내용 | 독립 결과 |
|---:|---|---|
| 0 | v1 계약과 상태 모델 | schema/golden tests |
| 1 | CLI/config/runner/report | adapter 없이 self-test 가능한 `aqg` |
| 2 | amplitude/harmonic/residual 분석과 gate | synthetic RED/GREEN 검증 |
| 3 | YinYeng renderer/adapter/config | 실제 core report |

## Phase 0: Contract — Completed

### Tasks

- [x] 네 가지 v1 JSON schema 작성
- [x] 상태 reducer와 protocol major 검사
- [x] output containment와 argv token 계약

### Success Criteria

- valid/invalid fixture 테스트
- required BLOCKED -> INCOMPLETE
- unknown protocol major 거부

## Phase 1: Global CLI — Completed

### Tasks

- [x] installable package와 `aqg` entry point
- [x] `doctor`, `plan`, `run`, `report`
- [x] TOML 크기 제한과 필수 필드 검증
- [x] JSON/Markdown/JUnit 출력
- [x] subprocess timeout/log capture
- [x] dependency-free zipapp 배포

### Success Criteria

- `python -m aqg --version` 통과
- 공백/ampersand path test 통과
- canonical report에서 projector 재생성

## Phase 2: Analysis/Gates — Completed for MVP

### Tasks

- [x] float32 WAV reader
- [x] peak/RMS/DC/finite
- [x] Goertzel H2/H3/H2~H7 density
- [x] dry residual, transient window metric
- [x] finite/lt/lte/gte/monotonic/ratio gate

### Success Criteria

- known sine metric 허용 오차 통과
- RED threshold가 exit 1
- analysis exception이 ERROR

FFT alias sweep, latency, rate/block comparison analyzer는 장기 계획의 다음 단계로 남긴다.

## Phase 3: YinYeng Integration — Completed for core suite

### Tasks

- [x] C++ renderer와 CMake option
- [x] Python batch adapter
- [x] 실제 `quality/aqg.toml`
- [x] digital silence, nonfinite, harmonic, level growth, transient, bass cases
- [x] native CTest import
- [x] WDF ON/OFF 실행

### Success Criteria

- 양 variant에서 native CTest와 AQG core 통과
- JSON/Markdown/JUnit 생성
- 기존 테스트 source 제거 없음
- validator/DAW는 별도 미수행 상태 유지
