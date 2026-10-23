# UI polish 검증 (2026-10-23)

브랜치 `feat/ui-hardware-polish`, 커밋 `020fb75` + `ea41401`. 수정 범위는 `Source/PluginEditor.{h,cpp}`, `Tests/EditorContractTests.cpp`, `Tests/UIShot.cpp`이다. DSP·파라미터·프리셋 코드는 건드리지 않았다.

## 비교
- 기본 크기: [compare-default.png](compare-default.png)
- 최소 크기: [compare-min.png](compare-min.png)
- 전체 캡처: `before/`, `step1/`, `after/`. 각각 3개 크기와 5개 스킨을 담았다.

## 바뀐 점
1. **간격**: 4 pt 토큰(4/8/12/16/24)을 쓴다. 바깥 여백 24, 섹션 간격 16, 라벨과 컨트롤 사이 4. 모듈은 좌우 대칭으로 놓고, 하단 모듈 셋은 폭과 간격이 같다.
2. **가독성**: 글꼴은 10.5/11.5/13/20/24 다섯 단계로 정리했다. 9 px 캡션은 없앴다. 캡션에 각인 그림자와 자간을 넣었다.
3. **버그 수정**
   - LINK가 태극 엠블럼을 덮던 문제: LINK를 BALANCE 아래로 옮겼다.
   - AUTO GAIN이 점 하나로 줄어 보이던 문제와 ANALOG FINISH에 글자가 없던 문제: 버튼 텍스트를 넣고 같은 폭의 세로 스택으로 바꿨다.
   - MIX를 더블클릭하면 0 %로 돌아가던 문제: 각 파라미터의 기본값으로 돌아가게 했다.
4. **입체감**
   - 페이스플레이트에 결 텍스처, 비네트, 랙 이어 나사를 넣었다.
   - 모듈은 그림자와 베벨이 있는 볼록 판이다.
   - 값 창, 콤보박스, MATCH 표시, 엠블럼 메달리온, 미터는 오목한 창이다.
   - 노브는 그림자 → 스커트 → 널링 → 머신드 캡 → 인디케이터 순으로 쌓았다. 조명은 고정이고 널링과 인디케이터만 돈다.
   - 토글은 LED 푸시버튼이고 켜지면 패널 안으로 들어간다. 미터는 LED 래더다.
   - LINK가 켜지면 Yang 노브가 반투명으로 흐려진다.
5. **모션**
   - 표시 위치만 VBlank(디스플레이 주사율) 기준으로 지수 보간한다. 파라미터는 보간하지 않는다.
   - Shift 드래그는 미세 조정이다(JUCE velocity mode, 감도 0.35).
   - 엠블럼과 헤더 스탬프도 같은 표시값을 따라 움직인다.
6. **성능**
   - 정적 레이어는 크기·스킨·스케일마다 한 번만 렌더한다.
   - 노브 본체는 이미지로 캐시하고 디바이스 픽셀 격자에 1:1로 그린다. 이 정렬 전에는 리샘플링 경로를 타서 2.2 ms가 걸렸다.

## 측정 (`YinYengUIShot` paint-probe, 2x)
| 항목 | ms |
|---|---|
| 매크로 노브 1개 (애니메이션 프레임 비용) | 1.18 |
| 전체 프레임 (리사이즈·스킨 변경 때만 발생) | 9.9 |
| 스냅샷 오버헤드 | 0.17 |

목표는 노브 1 ms 미만이었다. 1.18 ms로 약간 넘는다. 남은 비용의 대부분은 널링(약 0.34 ms)과 눈금 링이다.

## 테스트
- `YinYengEditorContractTests` PASS. 새로 추가한 검사:
  - `testLayoutSpacingIsUniform`: 대칭, 같은 간격, LINK와 엠블럼 비겹침, 헤더 한 줄, 캡션 10 pt 이상
  - `testKnobMotionEasesSettlesAndLeavesParametersAlone`
- 인트리 `build/`에서 ctest 10/11 PASS. `YinYengVST3Manifest`는 `&` 경로 문제로 실패한다(알려진 사항). /tmp 심볼릭 링크 Release 전체 빌드(`/tmp/yinyeng-build`)에서는 ctest **11/11 PASS**였다. VST3Manifest도 통과했다.

## 남은 게이트
- DAW 실제 로드(Ableton/REAPER), Retina와 1x 모니터 육안 확인, 리사이즈 중 체감
- 설치 바이너리 교체는 하지 않았다. 기존 설치 SHA256은 그대로 유지된다.
