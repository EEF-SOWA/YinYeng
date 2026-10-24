# UI balance pass 검증 (2026-10-24)

브랜치 `feat/ui-hardware-polish`. before 캡처는 `f29e527`, after는 이번 패스의 최종 빌드다. 수정 파일은 `Source/PluginEditor.cpp` 하나이고 DSP·파라미터·프리셋 코드는 건드리지 않았다.

## 비교
- 기본 크기: [compare-default.png](compare-default.png) (왼쪽 before, 오른쪽 after)
- 최소 크기: [compare-min.png](compare-min.png)
- 트라이그램 스킨: [compare-trigram.png](compare-trigram.png)
- 헤더 씰: [compare-seal.png](compare-seal.png)
- 전체 캡처: `before/`, `after/`. 각각 820×560·980×640·1180×760 세 크기와 스킨 5개.

## 바뀐 점
1. **중앙 열과 엠블럼**: 중앙 열을 `jlimit(104, 144, width / 8)`에서 `jlimit(120, 152, width / 7)`로, 엠블럼 박스 상한을 112에서 140 px로 올렸다. 실제 태극 지름은 기본 90 → 106 px, 최대 90 → 109 px, 최소 77 → 90 px다. 두 매크로 사이의 균형추로 읽히는 크기다.
2. **메달리온과 눈금**: 오목한 원판 위에 24개 눈금(3칸마다 장 눈금)과 12시 인덱스를 넣었다. 눈금은 왼쪽이 yin, 오른쪽이 yang tint라 회전하는 태극이 밸런스 다이얼로 읽힌다. 인덱스 삼각형은 메달리온 밖으로 삐져나오지 않게 안쪽을 향한다.
3. **트라이그램 스킨 충돌 제거**: 이 스킨은 이미 bagua 링이 눈금 역할을 한다. 같은 반경에 24개 눈금을 겹쳐 그리면 링이 뭉개져서, 이 스킨에서는 눈금과 인덱스를 생략한다.
4. **BALANCE 라벨**: caption에서 label로 올렸다(10.5 → 11.5 pt). 이제 LINK와 같은 타이포 계층이다.
5. **Yin 노브 대비**: 캡 색을 slate 쪽으로 올리고(`brighter 0.22 → 0.38`, base를 ink/slate 혼합으로) porcelain 1 px 링을 추가했다. 어두운 패널에서 Yang 노브와 같은 거리에서 읽힌다.
6. **Yang 패널 그라디언트**: `0.30/0.16`에서 `0.26/0.13`으로 낮춰 밝은 판 위 민트 캡션 대비를 확보했다.
7. **헤더 씰**: 22 → 24 px, 사각 테두리 → 2 px 인셋 라운드 테두리, `caption` → `label` + 자간 0.14. 테두리 색을 상속해 "YY"가 45 % 알파로 흐려지던 것을 92 %로 분리했다.
8. **LINK**: 80×24 → 88×32. 조밀한 플러그인 컨트롤의 32 pt 높이 기준을 맞췄다. 하단 스트립 토글은 고정 높이 행 예산 때문에 24 pt를 유지한다.

## 측정 (`YinYengUIShot` paint-probe, 2x)
| 항목 | before | after |
|---|---|---|
| 전체 프레임 | 9.01 ms | 8.65–9.23 ms |
| 매크로 노브 1개 | 1.06 ms | 1.03–1.09 ms |
| 스냅샷 오버헤드 | 0.15 ms | 0.15–0.18 ms |

after는 여러 회 측정한 범위다. 눈금 24개와 메달리온이 늘었지만 프레임 비용은 측정 잡음 안에서 그대로다.

## 검증
- `cmake --build /tmp/yinyeng-16x-build --target YinYengUIShot YinYengEditorContractTests` PASS (Release, universal arm64+x86_64). 체크아웃 경로에 `&`가 있어 `/tmp/yinyeng-src` 심볼릭 링크에서 빌드했다.
- `YinYeng_All`(VST3·AU·Standalone) Release 빌드 PASS. VST3 실행 파일 SHA256은 `b35eb7d5014d377b2776cc6db7e7a17777943d211ca298efb83b266d9bef301a`이고, 설치는 하지 않았다.
- `ctest` 12/12 PASS (17.5 s). `YinYengEditorContractTests`의 820·980·1180 레이아웃 검사와 LINK/엠블럼 비겹침 검사를 포함한다.
- 캡처 8장(3 크기 + 5 스킨)을 육안 확인했다. 기본·최소·최대 모두 클리핑이나 겹침이 없다. 트라이그램은 bagua 링과 눈금이 겹치던 중간 빌드를 따로 캡처해 제거를 확인했다.

## 루브릭 (캡처 기준 자체 평가)
| 기준 | before | after |
|---|---|---|
| 시각 계층: 매크로 대 균형추 | 3 | 4 |
| 중앙 구성이 컨트롤로 읽히는가 | 2 | 4 |
| 제작 디테일(베젤·눈금·인덱스) | 2 | 4 |
| 텍스트·씰 가독성 | 3 | 4 |
| 스킨 5종 일관성 | 3 | 4 |
| 터치 타깃 | 2 | 3 |

점수는 캡처를 보고 매긴 주관 평가이고 사용자 조사가 아니다.

## 남은 게이트
- DAW 실제 로드(REAPER/Ableton), pluginval, Retina 및 수동 리사이즈 체감, 청취는 하지 않았다. 캡처는 UIShot의 1x 스냅샷이다.
- 호버·드래그·포커스 상태는 캡처하지 않았다.
- 아직 별도 `eon_ui` 패키지는 없다. 공유 코드는 두 번째 플러그인에서 같은 패턴이 확인된 뒤에 뽑는다. 이번 변경은 그때 참조할 첫 화면 단위 근거다.
