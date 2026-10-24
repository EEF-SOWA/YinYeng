# Eco 티어 표기 정직성 결정 기록 (2026-10-24)

기준 커밋: `3f7a961` (branch `feat/quality-upgrade-eco-sync`).
범위: 표기와 문서만. DSP, 파라미터 ID, 프리셋, 스킨, 경로 배선은 바꾸지 않는다.
검증 자료: `docs/validation/2026-10-24-eco-tier-honesty/REPORT.md`.

## 문제

품질 콤보박스의 툴팁은 "Eco, Normal and High trade CPU for oversampling headroom and alias rejection"이었다.
문장은 티어마다 음질과 CPU를 맞바꾸는 서열이 있다고 약속한다. 실측으로는 그 약속이 성립하지 않는다.

- 세 티어는 같은 엔진을 돌린다. 다른 것은 하프밴드 스테이지 개수(1/2/3)뿐이다.
- 1 kHz 구동 톤의 배음비는 세 티어가 측정 바닥까지 일치한다 (H2 −32.0 dB, H3 −41.2/−41.3/−41.4 dB 등).
- 정현파 이득은 모든 측정 주파수에서 1.000 ± 0.006이다. 티어 간 차이는 안정된 파형의 서브샘플 위상이고, 주파수 응답의 기울기가 아니다.
- CPU는 48 kHz에서 Eco 21.0배, Normal 10.7배, High 5.5배 실시간이다.
- 지연은 세 티어가 같다. 경로별 보상 지연으로 교차 최대값에 맞춘다 (48/96/192 kHz에서 51/47/35 샘플).

## 결정

티어 셋은 그대로 둔다. 대신 Eco를 "가벼운 음색"이 아니라 "오버샘플링이 가장 얕은 경로"로 설명한다.

1. `Source/PluginEditor.cpp` 품질 콤보박스 툴팁을 사실 문장으로 바꾼다. 같은 엔진, 오버샘플링 깊이만 다름, Eco는 Normal CPU의 약 절반, High는 약 두 배, 음색·배음은 셋이 같고 지연도 같다.
2. `README.md` 제품 목록 문장과 `ARCHITECTURE.md` 품질 절을 같은 사실에 맞춘다. 특히 ARCHITECTURE의 "eco swaps stage 0 for the cheaper 51-tap set via ecoStage0"는 사실이 아니므로 고친다(아래 참고).
3. `Tests/EditorContractTests.cpp`에 `testQualityCopyDescribesTheMeasuredTiers()`를 추가해, 옛 문장이나 티어별 음색·앨리어싱 주장이 다시 들어오지 못하게 막는다.
4. 이름 없는 "보이싱"은 이 콤보박스가 아니라 프리셋 뱅크의 일이다.

## 문서와 트리 불일치

`ARCHITECTURE.md`는 Eco가 51-tap 스테이지 0 뱅크를 쓴다고 적었다. 실제 코드는 그렇지 않다.

- `Source/PluginProcessor.h:149-152`의 살아 있는 배선은 `QualityPath ecoPath { 1 }; QualityPath normalPath { 2 }; QualityPath highPath { 3 };`다.
- `Source/PluginProcessor.cpp:20`은 `const bool ecoStage0 = stages == 1;`로, 명목 스테이지 수가 1일 때만 51-tap 뱅크를 고른다. Eco가 바로 그 1이므로 44.1/48 kHz에서 71-tap 스테이지 0을 Normal·High와 똑같이 쓴다.
- 2인자 생성자 `QualityPath(std::size_t stages, bool useEcoStage0 = false)`(`Source/PluginProcessor.h:118`)와 `useEcoStage0` 멤버(:126)는 호출부가 없다. 51-tap 뱅크는 실제로는 잠들어 있다.
- `TEST_REPORT.md` 107–116행은 `testQualityTierLabelFollowsHostRate`와 "HIGH = NORMAL" 192 kHz 라벨 규칙을 기록하지만, 두 가지 모두 트리에 없다(`grep` 결과 0건).

## 열린 결정 (이번에 처리하지 않음)

"DSP-tier 후속 작업: `ecoPath{2, true}`로 51-tap 뱅크를 실제로 켜거나, Eco 티어를 없애거나." 이번 변경은 문서만 고치므로 셋 중 어느 쪽도 하지 않는다.
2인자 생성자는 지우지 않는다. 배선하면 DSP 계약과 렌더 결과가 바뀌는 변경이고, 티어 A 리뷰(승인 2건)와 청취 게이트가 필요하다.

## 검증

`ctest` 12/12 통과, AQG core 13개 검사 통과, pluginval 1.0.4 strictness 10으로 VST3와 AU 모두 SUCCESS.
DSP 변경이 없으므로 렌더 해시도 바뀌지 않는다. 전문은 `docs/validation/2026-10-24-eco-tier-honesty/REPORT.md`.
