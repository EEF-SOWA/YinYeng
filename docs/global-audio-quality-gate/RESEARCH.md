# Audio Quality Gate MVP Research

## Overview

YinYeng의 DSP 회귀 측정과 다른 오디오 프로젝트의 공통 품질 검사를 하나의 설치형
CLI로 통합한다. 글로벌 core는 제품 코드를 import하지 않고 프로젝트 adapter를
프로세스로 호출한다.

## Problem Statement

현재 수치 결과는 여러 C++ test의 assertion/stdout에 흩어져 있고 plugin validator,
artifact, UI, listening 증거와 동일한 상태 모델로 묶이지 않는다. 테스트 코드를 다른
프로젝트에 복사하면 metric 정의와 report 형식이 drift한다.

## User Stories / Use Cases

- 개발자는 `aqg run --suite core`로 DSP 렌더, 분석, CTest를 한 report에서 본다.
- CI는 JSON/JUnit과 exit code로 `FAILED`와 `INCOMPLETE`를 구분한다.
- 새 프로젝트는 config와 adapter만 추가하고 harmonic/RMS/DC 분석기를 재사용한다.
- release 담당자는 pluginval/auval/DAW 청취 미수행을 core pass와 혼동하지 않는다.

## Technical Research

### Approach Options

1. AQG와 제품 C++ 직접 링크: 빠르지만 JUCE/DPF/ABI 결합이 크다.
2. 범용 plugin host: 프로젝트 수정은 적지만 format/GUI/sandbox 복잡도가 첫 MVP에 과하다.
3. Python CLI + 외부 adapter: 오프라인 파일 비용은 있으나 ABI와 dependency 경계가 명확하다.

### Recommended Approach

3번을 채택한다. AQG는 Python 3.11+ 표준 라이브러리로 TOML, JSON, subprocess와 report를
처리한다. 제품 adapter가 float32 WAV를 만들고 AQG가 이를 분석한다. Python `wave`는
uncompressed PCM만 지원하므로 IEEE float WAV는 작은 RIFF reader를 직접 구현한다.

첫 YinYeng bridge는 Python protocol adapter가 C++ renderer를 argv로 호출한다. 이 구조는
batch protocol을 먼저 검증하면서 C++ JSON dependency를 제품에 넣지 않는다. 두 번째
제품까지 연결한 후 공통 C++ SDK를 추출한다.

### Required Technologies

- Python 3.11+ `tomllib`, `json`, `subprocess`, `unittest`
- PEP 621 `pyproject.toml`과 `[project.scripts]`
- C++20 YinYeng renderer
- CMake/CTest
- JSON + IEEE float32 WAV protocol

참고:

- [Python tomllib](https://docs.python.org/3.14/library/tomllib.html)
- [Python wave limitations](https://docs.python.org/3/library/wave.html)
- [Python pyproject and scripts](https://packaging.python.org/en/latest/specifications/pyproject-toml/)

### Data Requirements

- v1 project config, adapter plan/result, canonical report
- case별 WAV와 metric
- stable check ID, evidence tier, severity, status
- revision/dirty/config hash/tool version

## Integration Points

- `YinYengDSP`에 링크되는 `YinYengQualityRender`
- `quality/adapter/yinyeng_adapter.py`
- `quality/aqg.toml`
- 기존 CTest command import

## Risks and Challenges

- pure Python spectral analysis 속도: MVP는 exact-bin Goertzel만 사용하고 FFT/alias는 후속 단계.
- Python/C++ fixture 수치 차이: report 분석에 필요한 dry reference는 plan에서 동일 공식으로 재생성.
- adapter 오류를 제품 실패로 오분류: protocol/infra status를 별도로 유지.
- 글로벌 저장소 생성 권한 부재: 현재 workspace 안의 독립 package로 incubate하고 path coupling 금지.

## Open Questions Deferred

- 첫 global release의 배포 채널과 package name 예약
- 범용 C++ adapter SDK의 JSON 구현
- FFT 기반 alias analyzer와 performance baseline
- 두 번째 non-saturator 프로젝트 선택
