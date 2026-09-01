# Audio Quality Gate (AQG) 글로벌 설계안

상태: MVP 0.1 구현 완료 · 별도 글로벌 저장소 추출 전

이 문서 묶음은 YinYeng에서 시작한 품질 검사를 특정 플러그인의 C++ 테스트에
고정하지 않고, JUCE·DPF 및 독립 DSP 프로젝트가 공통으로 사용할 수 있는 글로벌
도구 `aqg`로 분리하기 위한 설계다.

핵심 원칙은 다음 한 문장으로 요약된다.

> 글로벌 코어는 제품의 의미를 추측하지 않고, 프로젝트는 작은 어댑터와 정책만 제공한다.

## 문서 지도

- [DESIGN.md](DESIGN.md): 전체 구조, 프로토콜, 품질 게이트, 리포트와 보안 경계
- [PROJECT_ADOPTION_GUIDE.md](PROJECT_ADOPTION_GUIDE.md): 새 프로젝트 조사부터 첫 report까지의 통합 절차
- [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md): 단계별 구현 순서, 난이도, 완료 조건
- [ADRS.md](ADRS.md): 주요 선택지와 트레이드오프를 기록한 아키텍처 결정
- [examples/yinyeng.aqg.toml](examples/yinyeng.aqg.toml): 다른 프로젝트가 복사해 시작할 수 있는 설정 예시
- [글로벌 패키지 README](../../tools/audio-quality-gate/README.md): 현재 실행·배포 방법

## 최종 사용 형태

글로벌 도구는 별도 저장소에서 설치하고, 각 오디오 프로젝트에는 최소한의 통합 파일만 둔다.

```text
Global installation
└── aqg                         # 공통 CLI와 분석 엔진

Each audio project
├── quality/aqg.toml            # 제품 프로필, 명령, 임계값
├── quality/adapter/            # 프로젝트 DSP를 호출하는 얇은 실행파일
├── quality/extensions/         # 제품 고유 분석기, 필요할 때만
└── quality/baselines/          # 승인된 비교 기준
```

현재 MVP에서 구현된 명령은 다음과 같다.

```sh
aqg doctor
aqg plan --suite core
aqg run --suite core
aqg report --format markdown,json,junit
```

`release`, `compare`, baseline, artifact/validator/UI runner는 다음 단계다. 현재 source는
`tools/audio-quality-gate/` 아래 독립 package이며 YinYeng 코드를 import하지 않는다.

`aqg`의 자동 통과는 실제 DAW 청취를 대신하지 않는다. 소스 테스트, DSP 렌더,
플러그인 validator, UI 캡처, 실제 호스트 로딩과 청취는 서로 다른 증거 등급으로
기록한다.
