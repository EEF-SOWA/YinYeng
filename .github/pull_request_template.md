<!--
리뷰 기준: CODE_REVIEW.md. 제출 전에 이 주석을 지운다.
티어는 변경된 파일 중 가장 높은 것을 고른다:
  A = Source/DSP/**            B = PluginProcessor, Presets, PluginTests
  C = PluginEditor, UIShot, EditorContractTests
  D = CMakeLists, cmake/**, .github/**, scripts/**
  E = quality/**, tools/audio-quality-gate/**, DSPTests, QualityFixtureTests.cmake
-->

## 무엇이 바뀌었나

<!-- 한 문단. 어떤 동작이 달라졌고 왜인가. -->

## 티어

- [ ] A — DSP 코어
- [ ] B — 플러그인 호스트 계층
- [ ] C — 에디터 / UI
- [ ] D — 빌드 / CI / 패키징
- [ ] E — 품질 툴링

건드린 최고 티어: <!-- A/B/C/D/E -->

## 공개 계약

- [ ] 공개 파라미터 ID / 범위 / 기본값 변경 없음
- [ ] 프리셋 인덱스·값 변경 없음
- [ ] 보고 지연 변경 없음
- [ ] 상태 직렬화 왕복 확인 (`link` 포함)

체크하지 못한 항목이 있으면 마이그레이션을 기술:

## 증거 블록

<!-- 실행한 명령과 출력. 측정 없는 주장은 리뷰 대상이 아니다. -->

| 게이트 | 명령 | 결과 |
|---|---|---|
| 전체 Release 빌드 | `cmake --build /tmp/yinyeng-review --parallel` | |
| CTest | `ctest --test-dir /tmp/yinyeng-review --output-on-failure` | / |
| AQG core | `aqg run --suite core` | |
| pluginval | `--strictness-level 10` VST3 | |
| auval | `auval -v aufx Yy01 EEFL` | |

A/B 티어 음질 측정 (지표, 이전 → 이후, 프로브 + 샘플레이트):

미수행 (명시할 것 — 침묵은 "미실행"으로 간주):

## 회귀 테스트

- [ ] 이 변경 없이는 실패하는 테스트를 추가했고, 실패 출력을 붙였다:

## 티어별 체크리스트

### A — DSP 코어
- [ ] 오디오 경로에 할당 / 락 / I/O / 로깅 없음
- [ ] 새 재귀 상태가 `prepare()`에서 초기화되고 `reset()`에서 0으로 지워짐
- [ ] 무음 입력에서 비트 단위 무음 유지
- [ ] 새 시간 상수가 레이트 불변 (Hz / ms / s, 샘플 카운트 아님)
- [ ] 비유한 입력이 재귀 상태에 들어갈 수 없음
- [ ] residual / gain 상한을 측정이 아니라 논증으로 제시
- [ ] 스테레오 링키지 여부를 명시적으로 결정 (공유 vs 채널별)

### B — 플러그인 호스트 계층
- [ ] 호스트 매트릭스 확인: 44.1/48/88.2/96/176.4/192 kHz × 32…1024 샘플, 모노 + 스테레오
- [ ] 품질 티어 전환이 클릭 프리이고 유계
- [ ] 바이패스 램프가 선형 unity, `reset()`이 전 상태 초기화
- [ ] **모든 지원 레이트에서 품질 선택자가 실제로 구분됨** (192 kHz Normal/High 비트 동일 사례 확인)

### C — 에디터 / UI
- [ ] 경계 / 리사이즈 한계를 `EditorContractTests`에 검증
- [ ] 값 기반 리페인트를 무효화로 증명 (스크린샷만으로는 불충분)
- [ ] `UIShot`을 기본 / 최소 / 최대 크기에서 재생성

### D — 빌드 / CI / 패키징
- [ ] 클린 빌드, `-Wall -Wextra -Wpedantic`에서 새 경고 없음
- [ ] Universal 2 유지
- [ ] 앰퍼샌드 없는 경로에서 빌드
- [ ] 새 의존성 고정 + `THIRD_PARTY_NOTICES.md` 등재
- [ ] CI 워크플로를 커밋 SHA에 고정

### E — 품질 툴링
- [ ] AQG 코어가 제품 비의존 유지
- [ ] **임계값 변경 선언**: 이전 값, 새 값, 근거 측정, 지표 의미 변경 여부
- [ ] **측정창이 기본파 정수 주기** (소수 주기면 누설을 폴드 성분으로 오계산)
- [ ] 새 규칙이 일부러 망가뜨린 입력에서 실패함을 증명

## 문서

- [ ] `ARCHITECTURE.md` 갱신 (구조·지연·계약이 움직인 경우)
- [ ] `README.md` 갱신 (빌드·타깃·증거 링크가 움직인 경우)
- [ ] `TEST_REPORT.md`에 날짜 항목 추가, "미수행" 목록 포함
- [ ] `THIRD_PARTY_NOTICES.md` 갱신 (의존성 변경 시)

## 음색 영향

- [ ] 없음
- [ ] 있음 — `docs/sound-quality/TOP-TIER-SOUND-PROGRAM.md` §5 청취 게이트를 예약 / 보류: <!-- 오너 + 일자 -->
