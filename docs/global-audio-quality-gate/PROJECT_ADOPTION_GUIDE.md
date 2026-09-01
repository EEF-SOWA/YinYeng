# AQG Project Adoption Guide

이 문서는 AQG가 구현된 뒤 YinYeng가 아닌 프로젝트에 연결할 때 사용하는 표준 절차다.
JUCE effect를 예로 들지만 DPF와 독립 DSP에도 같은 경계를 적용한다.

## 1. 먼저 제품의 품질 계약을 적는다

도구부터 연결하지 말고 다음 다섯 가지를 한 페이지에 정리한다.

1. 제품 종류: effect, instrument, analyzer 중 무엇인가
2. 반드시 보존할 공개 계약: parameter ID, state, latency, channel layout, preset
3. 제품이 의도하는 음향 특성: 투명, 비선형, dynamics, time-based 등
4. 지원 sample rate, block size, format, architecture
5. 자동화할 수 없는 최종 증거: 실제 host, UI 상호작용, 청취

예를 들어 saturator는 THD가 존재하는 것이 정상이고, limiter는 ceiling 초과가 결함이며,
reverb는 긴 tail이 정상이다. 이 의미는 글로벌 AQG가 추측하지 않는다.

## 2. 기존 증거를 인벤토리한다

아래 표를 프로젝트용으로 복사해 현재 상태를 채운다.

| 증거 | 현재 명령/파일 | AQG 연결 | 유지 여부 |
|---|---|---|---|
| 단위 테스트 |  | `native` runner | 유지 |
| DSP offline render |  | adapter | 점진 이전 |
| plugin contract |  | adapter/native | 유지 |
| artifact 검사 |  | artifact profile | 연결 |
| validator |  | validator runner | 연결 |
| UI snapshot |  | evidence attachment | 연결 |
| DAW/청취 |  | manual evidence | 사람 수행 |

통합 첫 단계에서 기존 테스트를 삭제하지 않는다. AQG는 증거를 모으고 공통 분석을
제공하며, 프로젝트 test framework를 강제로 교체하지 않는다.

## 3. 프로필을 선택한다

항상 `dsp/base`에서 시작하고 제품 종류에 따라 하나 이상을 추가한다.

```toml
profiles = ["dsp/base", "effect/base", "nonlinear/saturator"]
```

- synth/sampler: `instrument/base`
- compressor/limiter/gate: `dynamics`
- reverb: `time/reverb`
- delay: `time/delay`
- macOS VST3/AU: `platform/macos-plugin`
- JUCE editor: `ui/juce`

프로필을 고른 뒤 각 기본 검사를 다음 중 하나로 분류한다.

- `required`: 제품 회귀 또는 release를 막아야 함
- `advisory`: 추세를 보되 당장 release를 막지 않음
- `disabled`: 제품에 적용할 수 없음; 이유 필수

## 4. 프로젝트 어댑터를 만든다

### 4.1 CMake 경계

adapter는 최종 플러그인 bundle이 아니라 가능한 한 제품의 DSP/core library에 링크한다.
이렇게 하면 host 설치 없이 Q1을 빠르게 실행할 수 있다.

```cmake
option(PRODUCT_BUILD_QUALITY_ADAPTER "Build AQG project adapter" OFF)

if(PRODUCT_BUILD_QUALITY_ADAPTER)
    add_executable(ProductQualityAdapter
        quality/adapter/ProductQualityAdapter.cpp
    )
    target_link_libraries(ProductQualityAdapter PRIVATE ProductDSP aqg_adapter_sdk)
    target_compile_features(ProductQualityAdapter PRIVATE cxx_std_20)
endif()
```

`OFF` 기본값은 일반 사용자용 plugin build에 개발 도구를 끼워 넣지 않기 위함이다.
CI와 품질 build preset에서만 `ON`으로 켠다.

### 4.2 최소 adapter lifecycle

```text
describe:
  제품 ID, protocol, capability, parameter, preset, layout를 JSON으로 쓴다.

run:
  plan을 schema로 검증한다.
  각 case에 대해 processor를 생성하거나 명시적으로 reset한다.
  prepare(sampleRate, maxBlockSize, channels)를 호출한다.
  fixture와 automation event를 block pattern대로 처리한다.
  callback 밖에서 float32 WAV와 case metadata를 쓴다.
  case 실패를 기록하고 가능한 다음 case를 계속한다.
```

adapter는 임계값을 알지 않는다. 예를 들어 H3/H2 비율을 계산해 pass/fail하지 않고,
원본 audio를 AQG에 제공한다. processor 내부에서만 알 수 있는 latency나 allocation count는
metadata metric으로 제공할 수 있다.

### 4.3 효과와 악기의 차이

effect adapter는 input audio를 processor에 통과시킨다. instrument adapter는 plan의
note/CC event를 sample offset에 맞춰 전달하고 output만 기록한다. 이 차이는 capability로
표현하며 별도 global CLI를 만들지 않는다.

## 5. `quality/aqg.toml`을 작성한다

[YinYeng 예시](examples/yinyeng.aqg.toml)를 복사한 뒤 다음 순서로 줄여 작성한다.

1. project ID, kind, profile
2. configure/build/test argv
3. adapter command
4. `smoke`, `core`, `release` suite
5. 제품 고유 case와 rule
6. artifact와 validator

모든 외부 명령은 문자열 한 줄이 아닌 argv 배열로 적는다. build directory는 프로젝트
안의 고정 폴더를 강요하지 말고 AQG가 제공한 `{build_dir}`를 사용한다.

## 6. 임계값은 세 단계로 승격한다

처음 측정한 숫자를 바로 품질 기준으로 고정하면 현재 결함을 baseline으로 승인할 수 있다.

### 단계 A — 관찰

- metric을 생성하지만 `advisory`로 둔다.
- 여러 sample rate, block size, preset에서 분포를 수집한다.
- 명백한 수학적 invariant만 즉시 required로 둔다: finite, digital silence, protocol, path.

### 단계 B — 회귀 감지

- 알려진 정상 revision과 의도적으로 깨뜨린 RED 변형을 비교한다.
- RED를 검출하고 정상 revision을 안정적으로 통과하는 경계를 선택한다.
- 절대값과 상대 drift 중 어떤 방식인지 기록한다.

### 단계 C — 제품 품질 gate

- 청취/제품 의도와 metric 관계를 검토한다.
- 임계값과 이유를 project config에 커밋한다.
- release를 막는 `required`로 승격한다.

CPU 시간은 머신 변동이 크므로 처음에는 advisory로 시작한다.

## 7. 첫 실행과 판정

```sh
aqg doctor
aqg plan --suite smoke
aqg run --suite smoke
aqg run --suite core
```

확인할 항목:

- `report.json`, `report.md`, `junit.xml`이 같은 check 수와 상태를 나타냄
- revision, dirty flag, config/tool/adapter version이 기록됨
- output WAV와 log 경로가 report directory 안에 있음
- missing validator가 `BLOCKED`, analyzer crash가 `ERROR`로 분류됨
- required 미수행이 overall `INCOMPLETE`를 만듦

첫 baseline은 core suite가 안정된 뒤에만 승인한다.

## 8. CI 연결

권장 CI 순서는 다음과 같다.

```text
configure/build
  -> native tests
  -> AQG core adapter render/analyze
  -> artifact checks
  -> environment가 준비된 runner에서 validators
  -> report 업로드
```

플랫폼 validator는 모든 runner에 억지로 설치하지 않는다. 예를 들어 AU 검사는 AU 등록이
가능한 macOS runner에만 배치하고, 일반 Linux DSP runner에서는 해당 단계가 suite에
포함되지 않거나 명시적 `NOT_RUN`으로 남게 한다.

CI cache는 tool dependency와 build artifact를 가속할 수 있지만, `quality-results`의
이전 canonical report를 현재 결과로 재사용하면 안 된다.

## 9. 새 프로젝트 PR 체크리스트

- [ ] 제품 품질 계약과 지원 matrix가 문서화됨
- [ ] 기존 테스트/validator/UI/청취 증거가 인벤토리됨
- [ ] 최소 profile만 선택함
- [ ] adapter가 DSP callback에서 I/O·할당·logging을 하지 않음
- [ ] config command가 argv 배열임
- [ ] digital silence, finite, reset, output bound RED/GREEN 확인
- [ ] 제품 고유 rule의 음향 의미와 threshold 근거가 있음
- [ ] required/advisory/disabled 분류와 disabled 이유가 있음
- [ ] Markdown/JSON/JUnit 일치 확인
- [ ] `BLOCKED`와 `NOT_RUN`이 통과로 합쳐지지 않음
- [ ] baseline은 명시적 승인으로만 생성함
- [ ] 실제 DAW와 청취가 자동 테스트와 별도임

## 10. 다른 개발자 또는 에이전트에게 전달할 최소 정보

새 세션이나 다른 프로젝트에서 AQG 작업을 이어갈 때 아래 정보를 함께 전달한다.

```text
AQG CLI version and report schema:
Project repository and exact revision:
quality/aqg.toml path and hash:
Selected profiles and suites:
Adapter target and protocol version:
Build variants:
Last report path and overall status:
Required FAIL/ERROR/BLOCKED checks:
Artifact hashes:
Validator/host/UI/listening evidence actually performed:
Uncommitted project changes that must be preserved:
```

이 handoff는 “테스트 통과” 한 문장보다 중요하다. 어떤 binary와 어떤 환경에서 어느 증거
단계까지 완료했는지 알아야 다른 프로젝트에서도 결과를 과장하지 않고 이어갈 수 있다.
