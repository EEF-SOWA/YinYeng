# Audio Quality Gate Global Implementation Plan

상태: Proposed — 이 문서는 구현 순서이며 아직 완료 보고가 아니다.

## 1. 단계 개요

| 단계 | 결과 | 난이도 | 예상 위험 |
|---:|---|---|---|
| 0 | protocol/schema 고정, golden examples | 중 | 이후 호환성 비용 |
| 1 | 글로벌 CLI, runner, report 최소 기능 | 중 | 명령/경로 재현성 |
| 2 | 공통 DSP 분석기와 gate engine | 중상 | FFT/임계값 정확성 |
| 3 | C++ SDK와 YinYeng adapter | 중 | 기존 테스트 중복 |
| 4 | CTest/build/artifact/validator 통합 | 중상 | macOS/CI 환경 의존 |
| 5 | baseline, compare, performance trend | 중 | flaky benchmark |
| 6 | 두 번째 제품과 JUCE/DPF 템플릿 | 중상 | 잘못된 추상화 발견 |
| 7 | UI evidence와 수동 청취 workflow | 중 | 자동/수동 증거 혼동 |

전체를 한 번에 만들지 않는다. Phase 3까지가 사용 가능한 MVP이고, Phase 6의 두 번째
제품 통과가 “글로벌”이라는 주장을 검증하는 핵심 gate다.

## 2. Phase 0 — 계약 우선

### 작업

- `project-config-v1`, `adapter-plan-v1`, `adapter-result-v1`, `report-v1` JSON Schema 작성
- 정상/부분 실패/차단/waiver golden JSON 작성
- stable ID, 상태, exit code, evidence tier 목록 고정
- path containment와 argv token 규칙 정의
- protocol compatibility test 작성

### 완료 조건

- schema validator가 golden valid/invalid fixture를 정확히 구분
- required `BLOCKED`가 overall `INCOMPLETE`가 되는 테스트 통과
- unknown protocol major를 명확히 거부
- 문서 예시가 schema validation 통과

### 보류

실제 DSP 렌더와 plugin hosting은 하지 않는다.

## 3. Phase 1 — 글로벌 CLI MVP

### 작업

- 별도 `eon-audio-quality-gate` 저장소 생성
- `aqg --version`, `doctor`, `plan`, `run`, `report` 구현
- TOML config 로더와 schema validator 구현
- timeout, subprocess argv, stdout/stderr capture 구현
- evidence directory와 canonical report 작성
- Markdown/JUnit projector 구현

### 완료 조건

- 공백과 `&`가 있는 프로젝트 경로에서 self-test 통과
- 같은 입력 plan으로 canonical metric 결과가 동일
- interrupted run이 partial report와 원인을 남김
- output path 탈출 테스트 통과

## 4. Phase 2 — 공통 DSP 분석 MVP

### 작업

- deterministic silence/sine/impulse/transient fixture 생성
- peak, RMS, DC, NaN/Inf, Goertzel/FFT harmonic metric
- odd/even energy, THD, alias band energy
- latency 측정, reset/block/rate comparison
- 선언적 gate 연산자와 단위 검증
- analyzer별 synthetic RED/GREEN fixture

### 완료 조건

- 수학적으로 알려진 합성 신호에서 각 metric 오차 허용 범위 통과
- Hann/window와 normalization convention이 문서와 코드에서 일치
- sample rate가 바뀌어도 Hz 기반 band가 올바르게 매핑
- analysis failure가 product `FAIL`이 아닌 `ERROR`로 분류

## 5. Phase 3 — YinYeng 첫 통합

### 프로젝트 소유 파일

```text
quality/aqg.toml
quality/adapter/YinYengQualityAdapter.cpp
quality/baselines/              # 초기에는 비움
```

### 작업

- `YinYengDSP`에 링크되는 adapter CMake target 추가
- `describe`와 batch `run` 구현
- 기존 DSP 테스트와 같은 입력을 AQG plan으로 렌더
- 다음 제품 규칙을 config로 이전 또는 병행 정의
  - YIN odd dominance
  - YANG even dominance
  - 레벨별 harmonic density 단조 증가
  - attack/sustain density 관계
  - low-bass protection ratio
- 기존 CTest importer로 원래 테스트도 같은 report에 연결

### 전환 원칙

초기에는 기존 `Tests/DSPTests.cpp`와 `Tests/PresetRenderTests.cpp`를 제거하지 않는다.
AQG metric과 기존 assertion이 두 번의 연속 릴리스에서 일치한 뒤 중복 분석 코드만
공통화한다. 제품 회귀 assertion 자체는 계속 프로젝트에 둘 수 있다.

### 완료 조건

- WDF ON과 OFF build variant 모두 core suite 실행
- 현재 harmonic, transient, bass, preset 결과가 report에 수치로 기록
- 기존 CTest 결과와 AQG 판정 불일치 없음
- `aqg run --suite core`가 비정상 출력에서 non-zero exit

## 6. Phase 4 — 빌드·산출물·validator

### 작업

- CMake configure/build/CTest runner
- VST3/AU/Standalone artifact discovery
- SHA-256, bundle metadata, binary architecture 검사
- macOS codesign verify runner
- pluginval/targeted auval runner
- missing executable, missing install, permission issue를 `BLOCKED`로 분류

### 완료 조건

- pluginval 미설치를 제품 `FAIL`로 기록하지 않음
- auval이 component를 찾지 못한 경우 설치 증거 부재가 명확히 표시
- artifact hash가 report와 실제 file에 일치
- Universal 2 slice 검사가 arm64/x86_64를 개별 보고
- validator 미수행 상태에서 release 전체 결과가 `PASSED`가 되지 않음

## 7. Phase 5 — Baseline과 성능 추세

### 작업

- `compare`, `baseline inspect`, `baseline accept` 구현
- absolute/relative tolerance와 unit-aware comparison
- machine fingerprint, warm-up, repeat count 저장
- median/p95/max 및 realtime factor 저장
- metric drift Markdown 요약

### 완료 조건

- dirty tree에서 baseline accept 기본 거부
- config/tool major가 다르면 자동 비교 거부 또는 migration 요구
- 다른 머신의 CPU 값은 자동 gate하지 않고 참고값으로 표시
- baseline 완화와 제품 개선을 report에서 구분 가능

## 8. Phase 6 — 글로벌성 검증

YinYeng와 성격이 다른 두 번째 프로젝트를 선택한다. 권장 순서는 다음 중 하나다.

1. 리버브: tail/RT60을 통해 saturator 중심 추상화가 아닌지 검증
2. 신스/샘플러: MIDI/note lifecycle과 instrument adapter 확장 검증
3. DPF effect: JUCE 종속성이 core에 새지 않는지 검증

### 작업

- 두 번째 adapter 작성
- 필요한 새 profile만 추가
- 두 adapter의 protocol boilerplate를 C++ SDK로 추출
- framework별 template 생성
- 두 프로젝트 report schema 비교

### 완료 조건

- 글로벌 core에 제품 이름 조건문이 없음
- YinYeng 전용 metric은 YinYeng config/extension에만 존재
- 두 프로젝트가 같은 설치된 `aqg`로 실행
- 두 번째 제품 때문에 protocol breaking change가 필요하지 않음

## 9. Phase 7 — UI와 청취 증거

### 작업

- UI render 명령 import와 screenshot metadata
- size matrix, pixel diff, accessibility result attachment
- 수동 DAW/청취 evidence form
- host, plugin hash, preset, input source, monitor path, 평가자 기록

### 완료 조건

- screenshot 존재가 host loading으로 오해되지 않음
- DAW 실행만으로 plugin insertion/pass가 되지 않음
- listening evidence가 대상 binary hash와 연결됨
- Q6 미수행이 자동 DSP 통과로 상쇄되지 않음

## 10. 테스트 전략

AQG 자체 테스트와 제품 테스트를 분리한다.

### AQG 자체

- schema/golden contract tests
- synthetic analyzer truth tests
- subprocess timeout/error taxonomy tests
- path traversal/symlink containment tests
- deterministic report snapshot tests
- Windows/Linux/macOS config parsing tests; platform runner는 해당 OS에서 실행

### Adapter SDK

- malformed plan
- partial render failure
- multi-channel WAV round trip
- non-finite sample metadata
- odd block pattern
- reset between cases

### 제품 통합

- 기존 native tests 유지
- AQG RED test: 의도적으로 threshold를 좁혀 실패 검출 확인
- AQG GREEN test: 승인된 구현에서 통과
- adapter crash가 품질 `FAIL`이 아니라 infra `ERROR`인지 확인

## 11. 위험과 완화

| 위험 | 영향 | 완화 |
|---|---|---|
| 공통 임계값이 제품 의도를 훼손 | false fail/pass | core는 metric만, profile/project가 방향과 임계값 결정 |
| adapter 코드 중복 | 채택 비용 | 두 프로젝트 이후 실제 중복만 SDK로 추출 |
| benchmark 변동 | flaky CI | machine-scoped baseline, median/p95, advisory부터 시작 |
| validator 환경 차이 | 잘못된 제품 실패 | `BLOCKED` 상태와 doctor preflight |
| report schema drift | 과거 비교 불가 | versioned schema, golden migrations, 원본 보존 |
| 외부 명령 위험 | 경로/명령 오작동 | argv-only, allowlisted tokens, output containment |
| AQG가 새 test framework가 됨 | 기존 자산 폐기 비용 | CTest/JUnit import, 점진 전환 |

## 12. 첫 구현 백로그

순서대로 실행 가능한 최소 backlog다.

- [ ] 글로벌 저장소와 Python package skeleton
- [ ] 네 가지 v1 schema와 golden fixtures
- [ ] CLI/doctor/plan/report
- [ ] evidence store와 exit-state reducer
- [ ] deterministic fixture generator
- [ ] amplitude/numerical/harmonic analyzers
- [ ] C++ adapter header와 WAV writer
- [ ] YinYeng adapter target/config
- [ ] YinYeng core suite report
- [ ] CTest importer
- [ ] macOS artifact/validator runner
- [ ] baseline compare
- [ ] 두 번째 비-saturator 프로젝트 통합

## 13. 첫 릴리스 범위

`0.1.0`에는 다음만 포함한다.

- macOS 로컬 실행
- Python CLI
- CMake/CTest runner
- effect용 C++ adapter SDK
- silence, finite, output bound, RMS/peak, harmonic, latency, block/rate 비교
- JSON/Markdown/JUnit
- YinYeng reference integration

UI pixel diff, 자동 설치, 범용 플러그인 hosting, dashboard/server, neural perceptual
quality model은 첫 릴리스에서 제외한다. 실제 필요가 확인된 뒤 추가한다.
