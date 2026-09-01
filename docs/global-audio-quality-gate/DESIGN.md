# Audio Quality Gate (AQG) — Global Architecture Design

상태: Proposed
문서 버전: 0.1
기준 프로젝트: YinYeng
대상: JUCE, DPF, 독립 C/C++ DSP 및 향후 다른 오디오 프로젝트

## 1. 결정 요약

`AQG`는 별도 저장소와 버전으로 배포되는 글로벌 CLI다. 프로젝트 코드를 글로벌
프로세스에 직접 링크하거나 플러그인 번들을 임의로 로드하지 않는다. 각 프로젝트가
제공하는 작은 **어댑터 실행파일**을 안정된 JSON + WAV 프로토콜로 호출하고, AQG는
픽스처 생성, 분석, 기준 비교, 증거 저장과 리포트 출력을 담당한다.

이 구조에서 책임은 다음과 같이 나뉜다.

| 영역 | 글로벌 AQG | 프로젝트 |
|---|---|---|
| 공통 신호 생성·FFT·RMS·THD·DC·alias 분석 | 담당 | 사용 |
| 빌드/CTest/pluginval/auval 실행 조정 | 담당 | 명령과 산출물 위치 선언 |
| DSP 객체 생성·파라미터 설정·오디오 렌더 | 모름 | 어댑터가 담당 |
| 제품 고유 의미 | 모름 | 정책과 확장 검사로 선언 |
| 결과 스키마·Markdown·JSON·JUnit | 담당 | 임계값과 waiver 승인 |
| DAW 청취 판단 | 증거 슬롯만 제공 | 사람이 수행·기록 |

따라서 YinYeng의 “YIN은 홀수, YANG은 짝수” 규칙이 다른 리버브나 신스에
잘못 적용되지 않으면서, 무음·유한값·블록 크기·샘플레이트·CPU·바이너리 검증은
재사용할 수 있다.

## 2. 문제 정의

현재 오디오 프로젝트의 품질 증거는 보통 다음 위치에 흩어진다.

- C++ 단위 테스트와 CTest 로그
- 별도 렌더 테스트의 `stdout`
- pluginval/auval 결과
- 바이너리 아키텍처, 서명, manifest 검사
- UI 스크린샷
- DAW에서 사람이 한 청취 메모

이 상태에서는 테스트가 많아져도 “무엇이 실제로 검증됐고 무엇이 아직
미수행인지”를 프로젝트 간 동일한 방식으로 판단하기 어렵다. 또한 다른 플러그인에
재사용하려면 측정 코드와 리포트 코드를 반복 복사하게 된다.

AQG는 이 문제를 **공통 측정 엔진 + 프로젝트 어댑터 + 선언적 정책 + 증거 등급**으로
해결한다.

## 3. 목표와 비목표

### 3.0 설계 가정과 제약

- 초기 운영 주체는 오디오 DSP에 익숙한 개인 또는 소규모 팀이다.
- macOS/JUCE 프로젝트가 첫 대상이지만 core schema는 특정 framework를 참조하지 않는다.
- 제품 저장소는 서로 독립적으로 release되며 하나의 monorepo로 합치지 않는다.
- 품질 검사는 실시간 서비스가 아니라 로컬/CI에서 실행하는 offline workflow다.
- 중앙 서버나 cloud 계정 없이도 core suite가 완전히 동작해야 한다.
- 기존 CMake/CTest 자산과 dirty worktree를 존중하고 점진적으로 채택한다.
- 글로벌 도구가 제품 오디오 callback의 실시간 안전 계약을 변경할 수 없다.

이 제약에 맞춰 AQG는 서버나 microservice가 아닌 **모듈형 단일 CLI**로 시작한다.
확장이 필요한 경계만 외부 adapter/analyzer 프로세스로 둔다. 중앙 dashboard는 실제로
여러 머신의 결과 수집 요구가 생기기 전까지 설계 범위에 넣지 않는다.

### 3.1 목표

1. 하나의 글로벌 CLI를 여러 로컬 오디오 프로젝트에서 사용한다.
2. JUCE, DPF, 독립 DSP 코어를 같은 결과 스키마로 평가한다.
3. 프로젝트별 음질 의미와 임계값을 명시적으로 버전 관리한다.
4. 통과, 실패, 미수행, 환경 차단을 구분한다.
5. 사람용 Markdown, 자동화용 JSON/JUnit을 한 실행에서 만든다.
6. 결과에 소스 revision, dirty 상태, 설정 hash, 도구 버전, 산출물 hash를 남긴다.
7. 프로젝트의 실시간 오디오 콜백에 파일 I/O·할당·로깅을 추가하지 않는다.
8. 새 프로젝트가 템플릿으로 1일 이내 core suite를 연결할 수 있게 한다.

### 3.2 비목표

- 하나의 점수로 모든 플러그인의 “좋은 소리”를 판정하지 않는다.
- 자동 테스트 통과를 DAW 로딩 또는 청취 완료로 표현하지 않는다.
- 첫 버전에서 모든 VST3/AU/CLAP 플러그인을 범용 인프로세스 호스트로 로드하지 않는다.
- 외부 validator, SDK 또는 서명 도구를 자동 설치하지 않는다.
- 프로젝트의 기존 단위 테스트 프레임워크를 즉시 대체하지 않는다.
- 승인 없이 baseline이나 임계값을 자동 갱신하지 않는다.

## 4. 품질 증거 모델

AQG는 결과를 하나의 점수로 평탄화하지 않고 증거 계층으로 표시한다.

| 단계 | 이름 | 예시 | 자동화 가능성 |
|---:|---|---|---|
| Q0 | Source / Build | compile warning, sanitizer, CTest | 높음 |
| Q1 | DSP Render | finite, silence, THD, alias, transient | 높음 |
| Q2 | Plugin Contract | state, automation, latency, bypass | 높음 |
| Q3 | Artifact | format, architecture, manifest, signature | 높음 |
| Q4 | Validator / Host Scan | pluginval, auval, format scan | 환경 의존 |
| Q5 | UI Evidence | 크기별 렌더, pixel diff, accessibility | 중간 |
| Q6 | DAW / Listening | 실제 삽입, 재생, A/B 청취 | 사람 필요 |

Q0~Q3 통과만으로 Q4~Q6을 통과한 것으로 간주하지 않는다. 예를 들어 `auval`이
설치되지 않은 AU를 찾지 못하면 `FAIL`로 뭉개지 않고 `BLOCKED`와 원인을 기록한다.

### 4.1 검사 상태

모든 검사는 아래 상태 중 하나다.

| 상태 | 뜻 |
|---|---|
| `PASS` | 정의된 입력과 임계값에서 검사 완료 및 통과 |
| `FAIL` | 검사는 정상 실행됐으나 제품 결과가 임계값 위반 |
| `ERROR` | 어댑터, 분석기 또는 실행 인프라 자체가 실패 |
| `BLOCKED` | 필요한 도구, 권한, 설치 또는 호스트가 없어 실행 불가 |
| `NOT_RUN` | 현재 suite 범위에서 의도적으로 실행하지 않음 |
| `WAIVED` | 기한·사유·승인자가 기록된 예외 |

### 4.2 전체 판정

- 필수 검사 중 `FAIL` 또는 `ERROR`가 하나라도 있으면 `FAILED`.
- 필수 검사 중 `BLOCKED` 또는 `NOT_RUN`이 있으면 `INCOMPLETE`.
- 모든 필수 검사가 `PASS` 또는 유효한 `WAIVED`면 `PASSED`.
- 권고 검사는 전체 판정을 막지 않지만 보고서와 baseline 비교에 남는다.
- 숫자형 quality score는 추세 시각화에만 사용할 수 있고 release gate로 쓰지 않는다.

## 5. 시스템 컨텍스트

```mermaid
flowchart LR
    DEV[Developer / CI] --> CLI[aqg CLI]
    CLI --> CFG[Project aqg.toml]
    CLI --> PLAN[Test Plan Compiler]
    PLAN --> RUN[Runner]
    RUN --> NATIVE[CTest / build / validators]
    RUN --> ADAPTER[Project Adapter Process]
    ADAPTER --> DSP[Project DSP / Plugin Processor]
    RUN --> ANALYSIS[Built-in Analyzers]
    RUN --> EXT[Optional Project Analyzer Process]
    ANALYSIS --> GATE[Gate Engine]
    EXT --> GATE
    NATIVE --> GATE
    GATE --> STORE[Evidence Store]
    STORE --> REPORT[JSON / Markdown / JUnit]
```

중요한 경계는 AQG와 프로젝트 코드 사이의 **프로세스 경계**다. ABI, JUCE 버전,
C++ 표준 라이브러리 차이를 JSON과 WAV로 끊는다.

## 6. 배포와 저장소 구조

### 6.1 글로벌 도구 저장소

권장 별도 저장소 이름은 `eon-audio-quality-gate`이며 다음 구조를 갖는다.

```text
eon-audio-quality-gate/
├── pyproject.toml
├── src/aqg/
│   ├── cli.py
│   ├── config.py
│   ├── plan.py
│   ├── runner.py
│   ├── protocol.py
│   ├── gates.py
│   ├── evidence.py
│   ├── report/
│   ├── analyzers/
│   └── profiles/
├── schemas/
│   ├── project-config-v1.json
│   ├── adapter-plan-v1.json
│   ├── adapter-result-v1.json
│   └── report-v1.json
├── sdk/
│   ├── cpp/aqg_adapter.hpp
│   ├── juce/
│   └── dpf/
├── templates/
│   ├── effect/
│   ├── instrument/
│   └── analyzer-extension/
└── tests/
```

오케스트레이션과 분석은 Python 패키지로 제공하고, 프로젝트 어댑터는 프로젝트의
언어와 빌드 시스템으로 컴파일한다. 정식 릴리스는 고정된 dependency lock과 버전
태그를 사용하며 `uv tool` 또는 `pipx`로 전역 설치할 수 있게 한다. 설치 방식은
선택 가능하지만 `aqg --version`과 report schema는 동일해야 한다.

### 6.2 각 프로젝트에 남는 파일

```text
project/
├── quality/
│   ├── aqg.toml
│   ├── adapter/
│   │   └── QualityAdapter.cpp
│   ├── extensions/             # 선택
│   └── baselines/
│       └── main.json
├── quality-results/            # 생성물, 기본적으로 gitignore
└── CMakeLists.txt
```

사용자 머신의 전역 설정에는 `pluginval` 위치와 같은 **환경 경로만** 둔다. 제품의
임계값, suite, waiver는 반드시 프로젝트 저장소에 커밋해 재현성을 보존한다.

## 7. 주요 컴포넌트

### 7.1 CLI / Doctor

- 프로젝트 루트를 찾고 `quality/aqg.toml`을 로드한다.
- schema version과 profile 호환성을 검사한다.
- 필요한 build tool, validator, adapter, artifact를 확인한다.
- `doctor`는 상태만 보고하며 외부 도구를 자동 설치하거나 프로젝트를 수정하지 않는다.

### 7.2 Test Plan Compiler

프로필, suite, 프로젝트 override를 하나의 불변 실행 계획으로 합친다.

병합 우선순위는 다음과 같다.

```text
built-in defaults < selected profile < project config < explicit CLI override
```

CLI override는 개발용 임시 실험에만 허용하며, release suite에서는 report에
`non_reproducible_override=true`를 남기고 기본적으로 전체 통과를 허용하지 않는다.

### 7.3 Fixture Generator

공통 픽스처를 deterministic seed와 명시적 sample rate로 생성한다.

- digital silence
- impulse / step / DC
- sine, log sweep, multitone
- deterministic white/pink noise
- attack/sustain transient
- inter-channel phase fixtures
- effect용 음악성 합성 픽스처
- instrument용 MIDI/note sequence plan

모든 픽스처는 생성 파라미터와 SHA-256을 report에 기록한다. 저작권이 있는 음원은
기본 배포물에 포함하지 않는다.

### 7.4 Project Adapter Runner

프로젝트 어댑터는 AQG가 만든 plan을 받아 제품 DSP를 렌더한다. 한 test case마다
프로세스를 띄우지 않고 한 plan을 한 프로세스에서 배치 실행해 시작 비용을 줄인다.

어댑터 책임:

- DSP/processor 생성과 `prepare/reset`
- sample rate, block size, channel layout 적용
- 공개 파라미터·프리셋·automation event 적용
- 입력 픽스처 처리
- 출력 float WAV와 실행 메타데이터 저장
- latency, processor-reported 값, 내부 instrumentation 결과 전달

어댑터 비책임:

- pass/fail 임계값 판단
- Markdown/JSON 최종 report 생성
- baseline 승인
- 글로벌 도구 설치

### 7.5 Analyzer Registry

내장 분석기는 공통 신호와 메타데이터만 읽는다.

- amplitude: peak, RMS, crest, silence floor
- numerical: NaN/Inf, safety bound, DC
- spectral: FFT, THD, odd/even energy, alias energy
- time: latency, impulse response, tail, transient ratio
- consistency: sample-rate, block-size, channel, reset determinism
- performance: elapsed time, realtime factor, percentile callback time

프로젝트 고유 분석기는 별도 프로세스로 실행한다. AQG 프로세스에 임의 Python 모듈을
import하지 않아 dependency 충돌과 global state 오염을 피한다.

### 7.6 Gate Engine

분석 결과의 `metric_id`에 선언적 rule을 적용한다.

지원할 최소 연산자는 다음과 같다.

```text
lt, lte, gt, gte, between, approx, finite, monotonic,
ratio_lt, ratio_gt, ordered, unique, unchanged_within
```

복잡한 제품 의미는 arbitrary expression 대신 프로젝트 analyzer가 명시적 metric을
산출하고, gate는 단순한 임계값만 적용한다. 이 방식이 오류 메시지와 schema 검증을
명확하게 한다.

### 7.7 Evidence Store / Reporters

한 실행은 자체 포함 디렉터리를 생성한다.

```text
quality-results/2026-09-02T120000Z-fda28c0/
├── report.json                 # canonical result
├── report.md                   # 사람용 요약
├── junit.xml                   # CI 테스트 UI
├── run-manifest.json
├── logs/
├── audio/
├── spectra/
└── ui/
```

`report.json`이 원본이고 Markdown/JUnit은 투영 결과다. 리포트 생성기를 다시
실행해도 canonical report는 변경하지 않는다.

## 8. 프로젝트 설정 계약

설정 형식은 TOML을 사용한다. 사람이 읽고 diff하기 쉽고, JSON보다 주석에 유리하며,
YAML의 암시적 타입 문제를 피할 수 있기 때문이다. 공식 JSON Schema를 함께 제공한다.

최소 설정은 다음 의미를 포함한다.

```toml
schema_version = 1
project_id = "vendor.product"
kind = "effect"
profiles = ["effect/base"]

[build]
configure = ["cmake", "-S", ".", "-B", "{build_dir}"]
command = ["cmake", "--build", "{build_dir}", "--parallel", "4"]

[adapter]
command = ["{build_dir}/ProductQualityAdapter"]
protocol = 1

[[suites]]
id = "core"
checks = ["dsp.*", "native.ctest"]
```

명령은 shell 문자열이 아닌 argv 배열로 저장한다. `{project_root}`, `{build_dir}`처럼
허용된 토큰만 치환하고 명령 치환, glob, 파이프는 수행하지 않는다.

case는 하나의 명시적 렌더를 정의하고, case matrix는 preset·fixture·sample rate처럼
직교하는 축을 bounded cartesian product로 확장한다. matrix는 최대 case 수를 선언해야
하며 plan 단계에서 확장된 stable case ID를 확인할 수 있어야 한다. release 실행 중
adapter가 임의로 새 case를 추가할 수는 없다.

## 9. 어댑터 프로토콜 v1

### 9.1 명령

```sh
ProductQualityAdapter describe --output descriptor.json
ProductQualityAdapter run --plan adapter-plan.json --output-dir adapter-output
```

- `describe`: 지원 sample rate, layout, parameters, presets, instrumentation을 선언한다.
- `run`: 여러 case를 순서대로 실행하고 `adapter-result.json`과 오디오를 만든다.
- stdout은 짧은 사람이 읽는 진행 상황만 허용하고, 기계 결과는 파일로 교환한다.
- stderr는 diagnostic log로 보존한다.

### 9.2 Descriptor 핵심 필드

```json
{
  "protocol_version": 1,
  "adapter_id": "com.eonaudio.yinyeng.core",
  "adapter_version": "0.1.0",
  "product_kind": "effect",
  "capabilities": ["audio.render", "parameters", "presets", "latency"],
  "channel_layouts": ["mono", "stereo"],
  "sample_rates": [44100, 48000, 96000, 192000],
  "parameters": [
    {"id": "yin", "type": "float", "min": 0.0, "max": 1.0}
  ]
}
```

### 9.3 Render plan 핵심 필드

```json
{
  "protocol_version": 1,
  "run_id": "...",
  "cases": [
    {
      "id": "yin-only-375hz",
      "sample_rate": 48000,
      "block_pattern": [256],
      "channels": 2,
      "fixture": {"type": "sine", "frequency_hz": 375, "amplitude": 0.3},
      "duration_samples": 8192,
      "warmup_samples": 1024,
      "parameters": {"yin": 1.0, "yang": 0.0, "mix": 1.0}
    }
  ]
}
```

`block_pattern`을 배열로 둬 32/64/127/1024와 비정규 패턴을 같은 프로토콜로
표현한다. automation event는 sample offset과 parameter value 배열로 추가한다.

### 9.4 Result 핵심 필드

```json
{
  "protocol_version": 1,
  "adapter_id": "com.eonaudio.yinyeng.core",
  "cases": [
    {
      "id": "yin-only-375hz",
      "status": "rendered",
      "output_audio": "audio/yin-only-375hz.wav",
      "reported_latency_samples": 0,
      "elapsed_ns": 1842000,
      "diagnostics": []
    }
  ]
}
```

WAV는 v1에서 IEEE float32 little-endian으로 고정한다. raw binary보다 다른 분석
도구에서 검토하기 쉽고, 정수 PCM보다 clipping 이전 값을 보존하기 때문이다.

### 9.5 Exit code

| 코드 | 의미 |
|---:|---|
| 0 | 모든 요청 case 렌더 완료; 제품 품질 통과를 뜻하지 않음 |
| 2 | CLI 사용 오류 또는 protocol 불일치 |
| 3 | 입력 plan/config 오류 |
| 4 | 일부 또는 전체 case 렌더 실패; 상세는 result에 기록 |
| 5 | 내부 adapter 오류 |

## 10. 프로필과 검사 카탈로그

### 10.1 공통 프로필

| 프로필 | 기본 적용 대상 | 대표 필수 검사 |
|---|---|---|
| `dsp/base` | 모든 DSP | finite, silence, reset determinism, output bound |
| `effect/base` | audio effect | bypass, channel layout, latency, block/rate matrix |
| `instrument/base` | synth/sampler | note on/off, voice tail, stuck note, MIDI determinism |
| `nonlinear/saturator` | saturation/distortion | THD curve, odd/even, alias, DC, level growth |
| `dynamics` | compressor/limiter/gate | transfer curve, attack/release, overshoot |
| `time/reverb` | reverb | RT60, tail finite, silence recovery, stereo correlation |
| `time/delay` | delay | delay time, feedback stability, interpolation click |
| `platform/macos-plugin` | AU/VST3 | bundle, architecture, metadata, signature, validator |
| `ui/juce` | JUCE editor | size matrix, render artifact, accessibility contract |

프로젝트는 여러 프로필을 조합하고 특정 검사를 `required`, `advisory`, `disabled`로
재분류할 수 있다. 비활성화에는 반드시 이유를 기록한다.

### 10.2 공통 DSP 검사

| ID | 입력 | metric | 기본 판정 성격 |
|---|---|---|---|
| `dsp.digital_silence` | zero | output peak, DC | required |
| `dsp.non_finite_containment` | NaN/Inf/extreme | finite sample count | required |
| `dsp.output_safety` | stress fixtures | absolute peak | required |
| `dsp.reset_determinism` | 동일 plan 2회 | null RMS | required |
| `dsp.block_invariance` | 여러 block pattern | relative RMS/null | required |
| `dsp.rate_invariance` | 여러 sample rate | normalized feature drift | profile-dependent |
| `dsp.channel_contract` | mono/stereo/phase | channel error | required |
| `dsp.latency_contract` | impulse | measured vs reported samples | effect required |
| `dsp.bypass_contract` | tone + automation | null/click peak | effect required |
| `spectral.harmonics` | exact-bin sine | H2..Hn, THD, odd/even | nonlinear required |
| `spectral.alias` | high-frequency sweep | non-harmonic energy | nonlinear required |
| `dynamics.transient` | attack/sustain | peak and residual ratios | profile-dependent |
| `perf.realtime_factor` | deterministic corpus | median/p95/max | advisory, CI machine scoped |

임계값은 제품 프로필에서 결정한다. 예를 들어 완전 투명 EQ의 THD 기준과
saturator의 THD 기준은 반대일 수 있으므로 공통 엔진이 “낮을수록 좋다”고 가정하지 않는다.

## 11. YinYeng 통합 매핑

첫 프로젝트는 기존 테스트를 제거하지 않고 AQG와 병행한다.

| 현재 YinYeng 검증 | AQG 위치 | 분류 |
|---|---|---|
| digital silence, finite, output bound | 내장 `dsp/base` | 공통 |
| block split, 48/192 kHz time response | 내장 consistency analyzer + 정책 | 공통 |
| YIN H3 > H2, YANG H2 > H3 | harmonic analyzer + YinYeng rule | 제품 고유 |
| 입력 레벨별 harmonic density 증가 | harmonic analyzer + monotonic gate | saturator 공통/임계값 고유 |
| attack/sustain residual density | transient analyzer + YinYeng rule | 제품 고유 |
| 80 Hz 저역 보호 비율 | band-energy analyzer + YinYeng rule | 제품 고유 |
| Eco > Normal > High alias | alias analyzer + quality parameter sweep | 제품 고유 매핑 |
| 24 preset render/fingerprint | adapter preset enumeration + fingerprint | 재사용 가능 |
| WDF ON/OFF | CI build variant matrix | 빌드 정책 |
| PluginTests/EditorContractTests | CTest importer | 기존 테스트 유지 |
| VST3 manifest/architecture/signature | macOS artifact profile | 공통 |
| pluginval/auval | external validator runner | 환경 의존 |
| DAW A/B 청취 | 수동 evidence form | 사람 검증 |

YinYeng 어댑터가 공개해야 할 최소 capability는 `audio.render`, `parameters`,
`presets`, `reset`이다. oversampling 품질 검사는 `quality` parameter를 AQG plan에서
변경하는 방식으로 수행한다. WDF on/off는 런타임 파라미터가 아니므로 서로 다른 build
variant report를 비교한다.

## 12. 결과와 baseline 계약

### 12.1 Canonical report

필수 최상위 필드:

```json
{
  "schema_version": 1,
  "tool": {"name": "aqg", "version": "0.1.0"},
  "project": {
    "id": "com.eonaudio.yinyeng",
    "revision": "fda28c0",
    "dirty": true,
    "config_sha256": "..."
  },
  "environment": {},
  "artifacts": [],
  "suites": [],
  "checks": [],
  "overall_status": "INCOMPLETE"
}
```

각 check는 다음을 가져야 한다.

- stable `check_id`
- evidence tier Q0~Q6
- severity와 status
- 사용한 case/fixture
- metric 값, 단위, threshold, 비교 연산자
- stdout/stderr 또는 artifact 상대 경로
- duration
- blocked/failure reason
- 적용된 waiver

### 12.2 Baseline

baseline은 특정 report의 축약된 승인 snapshot이다.

- 기준 revision과 artifact hash
- aqg/config/schema 버전
- 비교 대상 metric과 허용 absolute/relative drift
- 승인자, 승인일, 이유

`aqg compare`는 새 결과와 baseline을 비교하지만 baseline을 수정하지 않는다.
`aqg baseline accept`는 명시적으로 별도 실행하며 dirty tree와 필수 검사 미완료 상태에서는
기본 거부한다.

### 12.3 Waiver

waiver는 다음 필드를 모두 요구한다.

```toml
[[waivers]]
check_id = "platform.auval"
reason = "CI runner cannot register Audio Units"
owner = "release-engineering"
expires = "2026-10-01"
issue = "EON-123"
```

만료된 waiver는 `ERROR`가 아니라 원래 check 상태로 돌아가며 report에 만료 사실을 남긴다.

## 13. CLI 사용자 흐름

### 13.1 새 프로젝트

```sh
aqg init --profile effect/base --profile nonlinear/saturator
aqg doctor
aqg plan --suite core
aqg run --suite core
```

`init`은 설정과 adapter 템플릿을 만들기 전에 생성 파일 목록을 보여주고, 기존 파일을
덮어쓰지 않는다.

### 13.2 일상 개발

```sh
aqg run --suite smoke
aqg compare --baseline main
```

smoke는 짧은 Q0/Q1, core는 전체 Q0~Q2, release는 가능한 Q0~Q5를 실행한다.
Q6은 `aqg evidence add listening ...`로 사람의 결과를 같은 report 계보에 연결한다.

### 13.3 CI

```sh
aqg run --suite core --report-dir artifacts/aqg
```

exit code:

- 0: `PASSED`
- 1: `FAILED`
- 2: `INCOMPLETE`
- 3: config/usage error
- 4: AQG infrastructure error

JUnit에서는 `FAIL`을 failure, `ERROR`를 error, `BLOCKED/NOT_RUN`을 skipped로 나타내되,
프로세스 exit code는 필수 gate의 `INCOMPLETE`를 구분한다.

## 14. 재현성과 성능 측정

- source revision과 dirty 파일 목록의 hash를 저장한다.
- CMake cache 전체 대신 품질에 영향을 주는 build option allowlist를 저장한다.
- OS, CPU architecture, compiler, sample format, AQG와 adapter 버전을 기록한다.
- 임의 신호 seed는 plan에 고정한다.
- 시간 기반 benchmark는 머신 fingerprint가 같은 baseline끼리만 자동 비교한다.
- 첫 실행 warm-up과 측정 반복 수를 분리한다.
- median, p95, max를 기록하며 단일 wall-clock 값만으로 DAW CPU를 주장하지 않는다.
- Universal 2는 arm64와 x86_64 slice 존재를 Q3에서 검사하고, 각 slice의 실제 실행은
  지원되는 runner에서 별도 case로 기록한다.

## 15. 실시간·보안 경계

### 15.1 실시간 안전

- 어댑터의 파일 I/O는 렌더 전후에만 수행한다.
- processor callback 내부에는 파일 I/O, lock, allocation, console log를 넣지 않는다.
- allocation 검사는 프로젝트가 instrumentation capability를 제공할 때만 사용한다.
- 입력 NaN/Inf fixture는 제품 API 경계에 제한하고, 결과 파일 writer까지 오염되지 않게 한다.
- timeout은 case와 stage 양쪽에 둔다.

### 15.2 명령 실행 안전

- 설정 명령은 argv 배열만 허용하고 shell expansion을 하지 않는다.
- 실행 working directory와 output root를 plan에 고정한다.
- adapter가 선언한 출력 상대 경로는 output root 밖으로 탈출할 수 없다.
- symbolic link와 `..` 경로를 정규화한 뒤 containment를 검사한다.
- 외부 validator 로그는 데이터로 취급하며 명령으로 재해석하지 않는다.
- release suite는 승인된 executable allowlist와 hash 기록을 지원한다.

### 15.3 파괴적 동작 금지

AQG 기본 명령은 플러그인 설치, AU cache reset, 코드 서명, 공증, baseline 변경을 하지
않는다. 이 동작은 명시적 subcommand와 별도 확인/CI 정책 아래에만 추가한다.

## 16. 확장 모델

### 16.1 Built-in analyzer 추가

여러 제품에서 의미가 동일하고, 입력/출력 오디오만으로 측정 가능한 기능만 core에 넣는다.

### 16.2 Project analyzer process

프로젝트 전용 분석기는 다음 형태다.

```sh
my-product-analyzer run --input analysis-request.json --output analysis-result.json
```

결과는 `metric_id`, 값, 단위, provenance만 출력한다. pass/fail은 AQG gate가 담당한다.

### 16.3 Framework adapter SDK

- C++ base protocol writer: JSON/WAV/경로 검증
- JUCE template: `AudioProcessor` 또는 core DSP wrapper
- DPF template: DSP callback wrapper
- 독립 DSP template: interleaved/deinterleaved buffer callbacks

SDK는 제품 DSP와 링크되지만 AQG 본체와는 ABI를 공유하지 않는다.

## 17. 운영 정책

### 17.1 버전 호환성

- CLI major version과 schema/protocol major version은 독립 관리한다.
- adapter protocol v1은 AQG가 최소 두 개 major release 동안 읽는다.
- 알 수 없는 필수 field는 거부하고, 알 수 없는 optional field는 보존한다.
- report migration은 원본을 덮어쓰지 않고 새 파일을 만든다.

### 17.2 품질 임계값 변경

임계값 변경 PR은 최소한 다음을 보여야 한다.

1. 이전 기준에서의 실패/통과 결과
2. 새 기준에서의 결과
3. 변경 이유와 청취 또는 회귀 근거
4. 영향을 받는 제품과 profile

테스트를 통과시키기 위한 무근거 완화는 금지한다.

### 17.3 오류 분류

- 제품 출력이 나쁨: `FAIL`
- adapter crash 또는 schema 위반: `ERROR`
- pluginval 미설치: `BLOCKED`
- release suite에서 제외된 청취: `NOT_RUN`
- 알려진 임시 예외: 만료 있는 `WAIVED`

이 분류를 유지해야 다른 프로젝트에서 결과를 정확히 비교할 수 있다.

## 18. 채택 완료 기준

AQG 글로벌 설계의 첫 채택은 아래를 모두 충족할 때 완료다.

- 별도 저장소에서 `aqg` 설치와 버전 확인 가능
- YinYeng와 두 번째 성격이 다른 프로젝트가 같은 AQG 버전을 사용
- 각 프로젝트에는 config + adapter만 존재하고 분석 엔진 복사본이 없음
- 두 프로젝트 모두 Markdown, JSON, JUnit 생성
- required `BLOCKED/NOT_RUN`이 green으로 표시되지 않음
- 결과에 revision, dirty state, config/tool/adapter 버전과 artifact hash 포함
- YinYeng 기존 CTest와 AQG 결과가 함께 보존됨
- pluginval/auval/DAW/청취의 증거 경계가 report에 분리됨

두 번째 프로젝트는 saturator가 아닌 신스, 리버브 또는 샘플러를 선택해야 글로벌
추상화가 실제로 제품 독립적인지 검증할 수 있다.
