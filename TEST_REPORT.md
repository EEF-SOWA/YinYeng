# Yin & Yeng test report

## 2026-08-28 — 상용급 리디자인 검증

### 실행 결과

| 검증 | 명령 | 결과 |
|---|---|---|
| 코어 클린 빌드 (Release, PLUGIN=OFF) | `cmake -S . -B build-core-clean -DYINYENG_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release && cmake --build build-core-clean --parallel 6` | 통과 (경고 없음) |
| 코어 CTest | `ctest --test-dir build-core-clean --output-on-failure` | 4/4 통과 |
| 전체 클린 빌드 (Release, VST3/AU/Standalone) | `cmake -S . -B /tmp/YinYengDev-build-plugin-clean -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/YinYengDev-build-plugin-clean --parallel 6` | 통과, `YinYeng_artefacts/Release/VST3/YinYeng.vst3` 생성 |
| 전체 CTest | `ctest --test-dir /tmp/YinYengDev-build-plugin-clean --output-on-failure` | 6/6 통과 |
| UI 렌더 3사이즈 육안 검사 | `YinYengUIShot /tmp/yy_uishots` (820×560 / 980×640 / 1180×760) | 통과 — 클리핑·겹침·잘린 라벨 없음 |
| pluginval `--strictness-level 10` | — | NOT RUN — pluginval unavailable |
| `auval -v aufx Yy01 Eons` | — | NOT RUN — AU not installed by explicit scope |

### 테스트 스위트 (6종)

- `YinYengDSPTests` — 안전성·유한성·블록 분할 일치·오버샘플링 경로
- `YinYengLevelMatcherTests` — auto-gain 레벨 매칭(볼륨 착시 방지)
- `YinYengFactoryPresetTests` — 24 프리셋 이름/값 고유성, 범위, 카테고리 카운트 {6,6,4,4,4}
- `YinYengPresetRenderTests` — 보컬·킥·스네어·드럼버스 픽스처 렌더 안전성, auto-gain ±6 dB,
  **Goertzel 스펙트럼 분석으로 YIN=홀수(3·5·7차) / YANG=짝수(2·4·6차) 지배 실증**,
  크리에이티브 뱅크가 보컬·버스 뱅크보다 THD 1.25배 이상 높음
- `YinYengPluginTests` — 프로세서/상태 계약
- `YinYengEditorContractTests` — 에디터 컨트롤·리사이즈 한계 계약

### 하모닉 성격 측정 (220 Hz 사인, 기본 대비 dB)

| 프리셋 | yin | yang | 홀수 배음 | 짝수 배음 |
|---|---|---|---|---|
| Odd Ritual | 0.91 | 0.06 | −2.78 dB | −26.03 dB |
| Even Bloom | 0.12 | 0.89 | −23.55 dB | −6.06 dB |
| Snare Crack | 0.19 | 0.74 | −19.50 dB | −7.82 dB |
| Body | 0.62 | 0.08 | −10.00 dB | −25.95 dB |

보수적 뱅크 최대 THD 0.3938 vs 크리에이티브 뱅크 최소 THD 0.5643.

### 수행하지 않은 항목

**Not performed: installation, signing, notarization, installer.** 사용자 지시에 따라
설치·코드사인은 보류했다. 따라서 DAW 실사용 검증(Task 10)과 `auval`은 아직 미수행이며,
위 결과는 소스·빌드·자동화 테스트·오프스크린 UI 렌더링 범위의 증거다.

---

## 2026-08-27 (이전 회차)

### 결과

| 검증 | 결과 |
|---|---|
| DSP 정적 빌드 (`YINYENG_BUILD_PLUGIN=OFF`) | 통과 |
| CTest: DSP smoke/safety 테스트 | 1/1 통과 |
| JUCE VST3/AU/Standalone 컴파일 | 통과 |
| 에디터 UI/APVTS 연결 컴파일 | 통과 |
| JUCE 빌드 후 CTest | 1/1 통과 |
| ASan/UBSan CTest (`detect_leaks=0`, macOS 지원 제약) | 1/1 통과 |

테스트는 48 kHz, 4096 샘플의 스테레오 톤을 사용해 다음을 확인한다.

- bypass 및 활성 처리 시 신호가 사라지지 않는지
- NaN/Inf와 과도한 출력이 없는지
- 3개 Yin 및 4개 Yang 알고리즘이 모두 실행되는지
- 멀티밴드와 4x 오버샘플링 경로가 안정적인지
- 동일한 스테레오 입력이 동일하게 유지되는지
- 모노 aliasing 포인터 경로가 정상인지
- 비정상 파라미터(NaN/Inf/범위 초과)가 안전하게 정규화되는지
- 단일 블록과 분할 블록 처리 결과가 일치하는지
- 임펄스·19 kHz 스트레스 입력이 안정적인지
- 2x/4x 오버샘플링 경로가 서로 구분되고 bounded인지

에디터에는 Input/Yin/Yin Curve/Yang/Yang Mix/Tape/Tape Bias/Tape Mix/Dry-Wet/Output
슬라이더와 Yin/Yang 알고리즘, 2x/4x 오버샘플링, Multiband 선택 컨트롤을 배치하고
APVTS attachment로 자동화·상태 트리를 연결했다. 이번 전체 빌드에서 이 연결부까지
컴파일 및 링크를 확인했다. 타이틀 영역에는 외부 리소스 없이 JUCE Graphics로
렌더링하는 Yin-Yang 벡터 로고를 추가했다.

## 재현 명령

```sh
cmake -S . -B build-core -DYINYENG_BUILD_PLUGIN=OFF
cmake --build build-core --parallel 4
ctest --test-dir build-core --output-on-failure
```

JUCE 전체 포맷 빌드는 다음과 같다.

```sh
cmake -S . -B build-plugin -DYINYENG_BUILD_PLUGIN=ON
cmake --build build-plugin --parallel 4
```

현재 작업 경로의 `Yin&Yeng` 앰퍼샌드 때문에 JUCE의 macOS VST3 후처리
셸 명령이 경로를 분리하는 문제가 있다. 따라서 전체 포맷 빌드는 동일
소스를 앰퍼샌드가 없는 임시 심볼릭 링크 경로에서 검증했으며, 컴파일과
CTest 모두 통과했다. 소스 코드의 오류가 아니라 JUCE/CMake 후처리 명령의
경로 quoting 문제다.

## 남은 출시 전 검증

- 현재 7-tap FIR 기반 oversampler를 polyphase half-band bank로 고도화
- 실제 플러그인 호스트에서 parameter automation/state restore 검증
- golden-file/null test 및 THD/aliasing 측정
- `auval` 및 Steinberg validator 실행

`/usr/bin/auval` 실행 파일은 확인했으나, 빌드된 AU bundle을 시스템
Audio Unit Components 경로에 설치하지 않은 상태에서는 Component를 찾지
못해 검증이 중단된다. 설치 권한을 포함한 배포 환경에서 다음 단계로
`auval -v aufx Yy01 Eons`를 실행해야 한다.
