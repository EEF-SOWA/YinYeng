# Audio Quality Gate Architecture Decision Records

## ADR-001: 글로벌 도구와 프로젝트 통합 파일 분리

### Status

Proposed

### Context

여러 오디오 프로젝트에서 분석 코드와 리포트 코드를 복사하면 수정이 분산되고,
각 프로젝트 결과 스키마가 달라진다. 반대로 모든 제품 정책까지 한 글로벌 저장소에
모으면 제품 변경이 글로벌 릴리스를 막는다.

### Options

| 선택 | 장점 | 단점 | 난이도 |
|---|---|---|---|
| 각 프로젝트에 전체 도구 복사 | 시작이 빠름 | drift, 중복 수정, 비교 불가 | 낮음→장기 높음 |
| 모든 것을 글로벌 monorepo에 포함 | 중앙 관리 | 제품 결합, 릴리스 병목 | 중상 |
| 글로벌 core + 프로젝트 config/adapter | 재사용·독립 버전·명확한 경계 | protocol 설계 필요 | 중 |

### Decision

글로벌 core + 프로젝트 config/adapter를 채택한다.

### Trade-offs

초기 protocol과 SDK 작업을 받아들이는 대신, 분석 로직과 리포트 포맷의 단일 출처를
얻는다. 제품 정책은 각 프로젝트 revision과 함께 유지한다.

### Revisit Trigger

세 프로젝트 이상에서 어댑터 코드의 70% 이상이 동일하면 framework adapter 생성기를
확대한다. 제품 정책을 글로벌 저장소로 이동하지는 않는다.

---

## ADR-002: 프로세스 어댑터 프로토콜

### Status

Proposed

### Context

JUCE/DPF 버전, compiler ABI, C++ 표준 라이브러리와 플러그인 format이 프로젝트마다
다르다. AQG가 모든 제품 DSP를 직접 링크하면 dependency 충돌과 빌드 조합이 폭발한다.

### Options

| 선택 | 장점 | 단점 | 난이도 |
|---|---|---|---|
| AQG에 C++ 라이브러리로 직접 링크 | 빠른 호출 | ABI·dependency 결합 | 중상 |
| 모든 VST3/AU를 범용 호스트로 직접 로드 | 프로젝트 수정 적음 | host/GUI/sandbox 복잡도 | 상 |
| 프로젝트 실행파일 + JSON/WAV | 언어·ABI 독립, 격리 | 파일 I/O와 protocol 비용 | 중 |

### Decision

배치형 프로젝트 실행파일 + JSON/WAV protocol을 채택한다.

### Trade-offs

인프로세스보다 느리지만 품질 검사는 오프라인 작업이며, 안정성과 이식성이 더 중요하다.
한 plan을 배치 실행해 프로세스 시작 비용을 제한한다.

### Revisit Trigger

render corpus가 파일 I/O 때문에 목표 시간의 30% 이상을 지속적으로 소비하면 shared
memory 또는 streaming protocol을 v2 옵션으로 검토한다. v1 호환은 유지한다.

---

## ADR-003: Python 오케스트레이터와 네이티브 프로젝트 어댑터

### Status

Proposed

### Context

FFT, report, JSON schema, subprocess orchestration은 Python 생태계가 빠르게 구현 가능하다.
반면 실제 DSP는 C++이며 프로젝트 빌드 정의와 동일한 compiler로 링크해야 한다.

### Options

| 선택 | 장점 | 단점 | 난이도 |
|---|---|---|---|
| 전체 C++ | 단일 언어, 빠름 | CLI/report/schema 개발 비용 | 상 |
| 전체 Python + plugin hosting | 분석 편함 | 제품 DSP 연결과 host 안정성 문제 | 상 |
| Python AQG + C++/native adapter | 역할별 적합한 언어 | 두 도구체인 관리 | 중 |
| Rust 단일 binary | 배포 안정성 | 팀 학습·DSP 연결 비용 | 중상 |

### Decision

Python 오케스트레이터와 프로젝트 네이티브 어댑터를 채택한다.

### Trade-offs

Python runtime과 lockfile 관리가 필요하다. 대신 제품 DSP에 Python을 포함하지 않으며,
정식 AQG 릴리스는 고정 dependency와 설치 가능한 CLI로 제공한다.

### Revisit Trigger

Python 설치가 CI/사용자 머신 실패 원인의 20% 이상이 되면 standalone executable
패키징을 먼저 검토하고, 그 후에도 해결되지 않을 때 core 언어 변경을 평가한다.

---

## ADR-004: Canonical JSON + Markdown/JUnit projection

### Status

Proposed

### Context

사람은 Markdown을 선호하지만 baseline 비교와 CI는 구조화 데이터가 필요하다. 여러
형식을 각 runner가 직접 만들면 값이 달라질 수 있다.

### Decision

versioned JSON report를 유일한 canonical result로 두고 Markdown과 JUnit을 여기서
생성한다. WAV, plot, screenshot, log는 상대 경로 evidence로 연결한다.

### Trade-offs

schema migration 책임이 생긴다. 대신 한 실행의 모든 출력 형식이 같은 사실을 표현한다.

### Revisit Trigger

대형 report의 읽기/쓰기 시간이 병목이 되면 JSON Lines 또는 columnar metric attachment를
추가하되 최상위 report contract는 유지한다.

---

## ADR-005: 점수보다 증거 등급과 명시적 상태 우선

### Status

Proposed

### Context

DSP 테스트 통과, pluginval, UI 렌더, 실제 DAW 청취는 서로 대체할 수 없다. 가중 평균
점수는 중요한 미수행 검사를 다른 통과 항목으로 상쇄할 수 있다.

### Decision

Q0~Q6 evidence tier와 `PASS/FAIL/ERROR/BLOCKED/NOT_RUN/WAIVED` 상태를 사용한다.
release gate는 required check의 논리 판정으로 결정하고, 숫자 점수는 추세 표시만 한다.

### Trade-offs

단일 점수보다 대시보드가 복잡해진다. 대신 검증 범위를 과장하지 않고 실제 blocker를
정확히 드러낸다.

### Revisit Trigger

여러 프로젝트 추세 요약에 점수가 필요해도 release 판정과 분리된 보조 지표로만 추가한다.

---

## ADR-006: TOML 프로젝트 설정과 argv 명령

### Status

Proposed

### Context

프로젝트 설정은 사람이 자주 검토하며 주석과 안정된 diff가 필요하다. 빌드 명령은 공백,
앰퍼샌드 등 shell-sensitive 경로에서도 안전해야 한다.

### Decision

프로젝트 설정은 TOML, 기계 결과는 JSON으로 사용한다. 외부 명령은 shell string이 아닌
argv 배열로만 선언하고 제한된 경로 토큰만 치환한다.

### Trade-offs

TOML parser와 별도 JSON Schema 변환 검증이 필요하다. 대신 YAML의 암시적 타입과 shell
injection/escaping 오류를 줄인다.

### Revisit Trigger

설정이 TOML로 표현하기 어려운 중첩 구조로 성장하면 JSON-compatible 내부 모델은
유지하면서 authoring format 추가를 검토한다.
