# Yin & Yeng test report

검증일: 2026-08-27

## 결과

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
