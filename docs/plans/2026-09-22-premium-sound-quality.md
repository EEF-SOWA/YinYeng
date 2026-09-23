# Yin&Yeng 프리미엄 음질 구현 계획

작성: 2026-09-22. 검토 소스 HEAD: `99aa2fd`.
범위: 구현 계획. 이번 검토에서는 DSP 수정, 새 빌드, 측정, 청취를 수행하지 않았다.

## 목표와 현재 위치

“UAD·Brainworx급”은 단일 수치나 구현 방식이 아니다. Yin&Yeng의 역할인
하모닉 컬러링에서 기준 제품에 견줄 음색, 입력에 따른 반응, 투명한 병렬 혼합,
일관된 자동화와 실시간 성능을 확보하는 것으로 정의한다. 특정 제품의 회로
동등성이나 브랜드 전체보다 우수하다는 주장은 목표에 포함하지 않는다.

현재 소스에는 ADAA-1/2, JUCE FIR 오버샘플링, WDF 결합/부하 네트워크,
바이어스 메모리, 저역 flux 상태, sag, 파라미터 스무딩과 레벨 매칭이 있다.
이름이 붙은 모델이 있다는 사실은 실물 회로를 정확히 재현했다는 증거가 아니다.
특히 YANG의 짝대칭 residual 계약과 실제 회로의 전체 전달 특성은 구분한다.

기존 9월 22일 보고서는 FIR/WDF blend와 공유 코어 변경을 측정했고,
YANG 밀도와 Eco alias의 상충을 기록했다. 그 수치는 과거 렌더의 결과이며
현재 설치 바이너리나 청취 품질을 이번에 재확인한 결과가 아니다.

## 1. 비교 기준과 실험 계약 고정

- 사용 가능한 정식 라이선스 제품 중 역할이 가까운 UAD 1개, Brainworx 1개를
  고른다. 제품/버전/모드/파라미터와 입력 보정값을 고정한다.
- 자체 기준으로 현재 릴리스와 dry도 포함한다. 외부 제품을 사용할 수 없으면
  자체 개선 평가는 계속하되 브랜드 수준 도달 판정은 보류한다.
- 보컬, 드럼 버스, 킥/베이스, 어쿠스틱, 전체 믹스에서 각각 다른 구간을 확보한다.
  튜닝용과 최종 평가용 구간을 분리한다.
- 동일 입력으로 레벨 sweep, 주파수 sweep, 두 톤, transient, 무음/잔향 복귀를
  렌더한다. Auto Gain off로 DSP를 측정하고 on의 펌핑/정착 시간은 별도 평가한다.
- 원본 렌더와 청취용 레벨 보정본을 함께 보존한다. 지연 정렬 후 청취용은
  동일 구간의 라우드니스 차이 0.1 LU 이내를 목표로 하며 true peak도 기록한다.

완료 조건: 재현 가능한 비교 매니페스트, baseline 렌더, 익명 청취 팩.

## 2. 품질 게이트를 먼저 수정

주요 파일: `quality/quality_order.py`, `quality/shaper_probe.py`,
`quality/sound_review.py`, `Tests/QualityFixtureTests.cmake`.

- Normal이 Eco보다 반드시 12 dB 개선되어야 한다는 상대 조건을 절대 품질
  합격 조건으로 쓰지 않는다. Eco 개선으로 모드 차이가 줄어드는 경우도 허용한다.
- 입력 레벨·주파수·매크로별 absolute alias 한계와 기준 대비 회귀 한계를
  분리한다. 수치 한계는 동일 프로토콜 baseline과 청취로 정하고 버전 관리한다.
- alias를 줄인 것과 고역/하모닉 자체를 없앤 것을 구별한다. 대역 응답,
  H2~H9 분포, IMD, transient와 함께 판정한다.
- IMD의 의도된 컬러와 불쾌한 부작용을 구분한다. THD 최소화 자체를 목표로 삼지 않는다.
- 높은 배율의 수렴 확인된 오프라인 참조를 추가해 alias 추정의 유효성을 확인한다.
  서로 다른 probe/매크로 집합의 dB 값을 직접 비교하지 않는다.

완료 조건: 좋은 Eco가 상대 격차 부족으로 탈락하지 않고, 하모닉 감소를
alias 개선으로 오인하지 않는 판정과 해당 회귀 사례 검증.

## 3. 비선형 경로를 분리해 개선

주요 파일: `Source/DSP/HarmonicEngine.cpp`, `AnalogEvenStage.cpp`,
`YinYengDSP.cpp`, `Source/PluginProcessor.cpp`.

1. analytic shaper, WDF, flux, bias, sag, finish를 내부 실험 스위치로 각각
   분리해 alias/IMD/음색의 원인을 찾는다. 공개 파라미터 추가는 뒤로 미룬다.
2. YANG의 drive 정규화, operating point, 결합/부하 시정수를 한 번에 하나씩
   조정한다. WDF blend는 품질 순서 테스트 통과만을 이유로 0.35에 고정하지 않는다.
3. 저역 음정감, 강한 transient 뒤 회복, 보컬 치찰음이 나빠지는 후보는 제외한다.
4. 실제 참조에서 현재 모델로 설명할 수 없는 반응이 확인될 때만 multi-node
   triode 또는 hysteresis를 도입한다. 새 모델은 수렴/실시간 비용 검증을 포함한다.

선형 FIR 필터 자체가 IMD를 생성한다고 해석하지 않는다. 필터가 비선형단의
입력/위상/레벨에 미치는 효과와 전체 경로의 측정 차이를 분리해서 확인한다.

완료 조건: 독립된 원인 설명, 재현 가능한 개선 측정, 음색 회귀 없는 청취 후보.

## 4. 품질 모드와 혼합·게인 완성

- Eco/Normal/High는 각각 CPU·지연·alias 예산을 갖는다. Eco의 2x 유지 대
  저비용 4x, High의 추가 비용은 실측 개선을 보고 결정한다.
- 44.1/48/88.2/96 kHz와 32/64/128/256/512/1024 sample에서 점검한다.
- Mix 0/25/50/100%, bypass, Quality 변경의 지연 정렬·클릭·콤필터링을 검사한다.
- Auto Gain은 저역 지속음과 보컬 휴지부에서 펌핑/과도한 보상을 확인한다.
- stereo tolerance는 중앙 정위와 mono 합산을 통과한 후 선택적으로 채택한다.
- 초기 RT 예산: 지정 장비의 목표 세션에서 callback p99가 block 시간의
  50% 이하, 10분 재생 중 관측된 deadline 초과 0회. 이는 브랜드 기준이 아닌
  프로젝트 제안값이며 인스턴스 수·장비·계측 부하를 함께 고정한다.

완료 조건: 각 모드의 실제 효용과 비용, 모드 전환 및 병렬 혼합의 안정성 기록.

## 5. 청취로 채택하고 최종 바이너리 검증

- 익명·무작위 순서의 baseline/candidate/reference 평가를 최소 두 번 진행한다.
  ABX는 차이 식별, 별도 선호 평가는 채택 판단에 사용한다.
- 거칠음, 저역 선명도, transient, 밀도, 공간 안정성을 평가하고 평가 구간과
  청취자 수를 명시한다. 무승부는 무승부로 기록한다.
- 필수 용도에서 baseline보다 반복해서 나빠지는 후보는 보류한다.
  특정 비교 제품·설정·소재에서 경쟁력이 확인된 범위만 주장한다.
- 최종 변경 후 CTest → pluginval strictness 10(VST3/AU) → auval →
  Ableton Live/REAPER 각각의 로드·자동화·저장/재호출·렌더 순으로 완료한다.
- soundcraft 측정과 DAW/청취 증거를 분리한다. 바이너리 SHA256, 호스트 버전,
  샘플레이트, 버퍼 크기를 기록하고 측정 호스트/입력/설정 해시도 보존한다.

## 실행 순서

게인 스테이징과 엔진 드라이브 법칙은 소스에 반영됐고 arm64 Release에서
CTest 11/11을 통과했다. 아직 설치하지 않았으므로 다음 묶음은 비단조 구간
분리 측정과 함께 설치, pluginval/auval, Ableton/REAPER 로드·자동화·리콜을
한 번에 통과시키는 것이다. 청취 채택과 품질 모드 최적화는 그 뒤에 둔다.
현재 미추적 Ableton 작업 파일은 보존한다. 과거 실험은 조건이 같으면 재사용하고,
새 변경이 영향을 준 경로만 다시 측정한다.

## 측정 기반 우선순위 갱신 (2026-09-22 UAD 드라이브 스윕)

`docs/validation/2026-09-22-uad-reference/REPORT.md`의 스윕 결과로 아래
우선순위를 조정한다. 결론은 다음과 같다. 하모닉의 양은 부족하지 않다.
동일 출력 레벨에서 Yin&Yeng의 THD는 드라이브된 610-A와 같은 범위(약 1%)이고
압축을 끈 LA-2A(약 0.2%)보다 높다. 차이는 양이 아니라 입력에 따른 반응의
모양이다.

1. 게인 스테이징 — 완료. `softCeiling`을 mix와 output 뒤의 출력단으로
   옮겼다(`Source/DSP/YinYengDSP.cpp`). mix=1, output=0 dB에서는 수학적으로
   같은 식이므로 기준 경로는 그대로이고, 무릎 아래 모든 측정점이 소수점 셋째
   자리까지 일치하는 것으로 확인했다. 드라이브 후 트림(-12 dB)에서 +18 → +24 dB
   입력의 THD가 9.961% → 27.993%에서 2.003% → 2.252%로 내려갔고, mix=0.5에서
   0 dBFS를 넘던 출력(+1.55, +3.44 dBFS)이 -0.17 dBFS로 제한된다.
   arm64 Release CTest 11/11 통과. HEAD 대조 빌드가 설치본과 1.1e-5 dB 이내로
   일치해 인과성이 확인됐고, 별도 에이전트가 100 Hz·500 Hz에서 같은 knee
   bracket(+15.0~+16.5 dB)과 0.98 ceiling peak를 독립적으로 재현했다.
   남은 게이트: 설치, pluginval/auval, Ableton/REAPER 로드·자동화·리콜, 청취,
   설치 바이너리 기준 재측정.
2. 엔진 드라이브 법칙 — 완료. `programWeight`의 `min(envelope*3, 1)`
   클램프가 정규 기준음에서 약 +13.5 dB에 포화되어 밀도가 평평해지던 문제를
   `YINYENG_LEVEL_DENSITY`(기본 1.0) 제곱근 추적으로 바꿨다
   (`Source/DSP/HarmonicEngine.cpp`). balanced THD가 +9 → +24 dB 입력에서
   1.01% → 2.25%이던 것이 1.01% → 4.12%가 되고, dB당 기울기가 0.46에서 0.81로
   올라 610-B(1.17)에 접근한다. +9/+10.5 dB 입력은 깊이 0과 출력이 비트
   동일해 조용한 구간은 그대로다. 깊이 1.5는 11/11 통과, 2.0은
   `testAdaaReducesHarmonicAliasFold`의 ADAA fundamental 계약을 깨므로 사용
   가능 범위는 0~1.5이고 그 안에서 1.0을 골랐다. 남은 게이트: 청취, 설치,
   pluginval/auval, DAW.
3. 비단조 구간 — 원인 규명 완료. 홀수 경로의 H3 하락은 상태 변수·ADAA·triode
   스테이지가 아니라, 드라이브 tanh가 만드는 3차 성분과 셰이퍼 다항식이 만드는
   3차 성분이 반대 위상으로 상쇄되는 널이다. 정적 식
   0.75·tanh(2a)^3 + 0.25·tanh(2a)^5 만으로 위치까지 재현되고, 최소점에서 3차
   위상이 180°에서 0°로 뒤집힌다. 드라이브를 선형으로 두면 단조롭다.
   레버는 드라이브 깊이(1.0으로 낮추면 널이 +25 dB 입력으로 밀려남)와 다항식
   균형(3차만 남기면 오히려 깊어짐)이며, 완전 제거는 "포화를 다항식 뒤로
   옮긴다" 같은 토폴로지 변경이다. 남은 결정은 널을 실사용 범위 밖으로 밀지,
   토폴로지를 바꿀지다. 짝수 경로의 +18 dB 정점 후 하락은 같은 종류인지
   아직 분리하지 않았으므로 다음 측정에서 확인한다.
4. yin 매크로의 레벨 결합. 입력 고정에서 yin 0.25 → 1.0이 기본파를 3.87 dB
   올린다. 홀수 residual 0.75x^3 + 0.25x^5가 정현파에서 기본파 성분을 만들기
   때문이므로 공식상 예상된 동작이다. 의도로 확정하면 문서화하고, 아니면
   기본파 성분을 줄이는 형태로 다듬는다.
5. 앞 묶음(비교 매니페스트, 품질 게이트 수정)은 유지한다. 게이트는 모드 간
   상대 격차가 아니라 동일 출력 레벨에서의 절대 한계와 회귀 한계를 본다.

검증은 같은 매니페스트(`quality/reference/manifests/`)를 다시 돌려
`quality/reference_harmonics.py`로 같은 표를 재생성하는 방식으로 한다.
`reference_harmonics.py`는 `--frequency-hz`가 렌더 주파수와 다르면 조용히
무의미한 값을 낸다(실제로 이번 디버깅에서 500/2000 Hz 렌더를 1 kHz로 계산해
가짜 이상을 만들었다). `YinYengQualityRender`는 플러그인과 함께 빌드되면
APVTS에 없는 DSP 전용 필드를 무시하므로, 그런 스위치를 쓸 때는
`-DYINYENG_BUILD_PLUGIN=OFF`로 DSP 전용 렌더러를 따로 빌드한다.
1 kHz 정상 상태 정현파만으로는 부족하므로, 저역·transient·두 톤과 청취
게이트는 별도로 남는다.

참고한 로컬 자료:

- `docs/validation/2026-09-22-fir-oversampling/REPORT.md`
- `docs/validation/2026-09-22-circuit-network/REPORT.md`
- `docs/validation/2026-09-22-eon-dsp-core-adoption/REPORT.md`
- `/Users/sungha/Documents/Codex/audio-knowledge/validation/validation-gates.md`
- `/Users/sungha/Documents/Codex/audio-knowledge/sound-craft/README.md`
