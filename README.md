# YinYeng

**한국어** | [English](README.en.md)

YinYeng은 EON Audio의 macOS용 하모닉 컬러 플러그인입니다. 두 개의 매크로가 프로그램 레벨에 반응해 홀수 배음과 짝수 배음을 더합니다. 풀밴드 드라이 신호는 그대로 유지되며 하모닉 잔여 성분만 더해집니다.

![YinYeng interface](docs/yinyeng-ui.png)

## 다운로드

**[최신 릴리스 다운로드](https://github.com/EEF-SOWA/YinYeng/releases/latest)**

| 플랫폼 | 파일 | 포맷 |
| --- | --- | --- |
| macOS (Universal 2, macOS 11 이상) | `YinYeng-macOS.zip` | VST3, AU, Standalone |
| Windows x64 | `YinYeng-Windows-x64.zip` | VST3, Standalone |

설치 방법은 ZIP에 들어 있는 `INSTALL.txt`를 참고하세요. macOS 빌드는 ad-hoc 서명만 되어 있고 공증되지 않아 처음 실행할 때 차단될 수 있습니다. Windows 빌드는 GitHub Actions에서 자동으로 빌드하며, DAW에서 테스트하지 않았습니다.

Windows에서는 macOS 전용 서체가 다른 서체로 대체되어 화면이 스크린샷과 다르게 보입니다.

## 주요 특징

- YIN은 다항식 셰이퍼와 푸시풀 트라이오드 스테이지로 홀수 배음(3차, 5차)을 추가합니다.
- YANG은 다항식 셰이퍼와 WDF 다이오드 캐스케이드로 짝수 배음(2차, 4차)을 추가합니다.
- 3단계 오버샘플링을 지원하는 안티에일리어싱(ADAA) 드라이브
- Auto Gain으로 처리된 출력 레벨을 입력 레벨에 자동으로 맞춥니다.
- 중앙 태극 문양 주위의 실시간 밸런스 게이지 및 클립 홀드 지원 피크 미터
- 24개의 팩토리 프리셋과 세션에 저장되는 사용자 프리셋
- 4가지 에디터 스킨: KILN PAPER, YIN YANG, CRYO MAGMA, LACQUER

## 지원 포맷 및 요구 사항

- VST3, Audio Unit (`aufx Yy01 Eons`), Standalone
- macOS 11 이상 (명시된 최소 버전), 모노 또는 스테레오
- 빌드에는 CMake 3.22+, Python 3, Xcode Command Line Tools가 필요합니다. 첫 configure 시 CMake가 JUCE, chowdsp_wdf, eon-platform을 다운로드합니다.

## 조작법

| 컨트롤 | 범위 | 용도 |
|---|---:|---|
| YIN | 0 to 100% | 홀수 배음 양 |
| YANG | 0 to 100% | 짝수 배음 양 |
| BALANCE | 표시기 | 어느 매크로가 얼마나 우세한지 표시 |
| LINK | On/off | YIN으로 두 매크로를 함께 제어; 해제 시 저장된 YANG 값 복원 |
| INPUT | -24 to +24 dB | 하모닉 스테이지 입력 드라이브 |
| MIX | 0 to 100% | 드라이/웨트 패러렐 블렌드 |
| OUTPUT | -24 to +24 dB | 최종 출력 트림; 0 dB 초과 시 테이프 스테이지를 드라이브 |
| AUTO GAIN | On/off | 출력 레벨 자동 매칭; MATCH에 적용된 게인 표시 |
| ANALOG | On/off | 고역대 부드러움과 미세한 노이즈 플로어 추가 |
| BYPASS | On/off | 레이턴시 보정 바이패스 |
| PUNISH (逆鱗) | On/off | 하모닉 스테이지를 12 dB 더 강하게 드라이브하고 추가된 컬러를 되감음 |
| QUALITY | Eco, Normal, High | 오버샘플링 단계. 모든 단계가 동일한 레이턴시 보고: 48 kHz 기준 51샘플 |

## 빌드 및 테스트

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

번들은 `build/YinYeng_artefacts/Release/`에 생성되며 자동으로 설치되지 않습니다. 로컬 빌드는 호스트 아키텍처를 타깃으로 하며, Universal 2(arm64 + x86_64) 아티팩트를 빌드하려면 `-DYINYENG_UNIVERSAL_BUILD=ON` 옵션을 전달하세요.

체크아웃 경로에 `&` 같은 셸 메타문자가 포함되어 있으면 VST3 매니페스트 단계가 실패합니다. 예를 들어 `ln -s <repo> /tmp/yinyeng-src && cmake -S /tmp/yinyeng-src -B /tmp/yinyeng-rel`처럼 깨끗한 경로를 통해 빌드하세요.

지원되는 모든 크기와 스킨으로 에디터 스크린샷을 렌더링하려면:

```bash
./build/YinYengUIShot uishots
```

에디터 렌더링을 `Tests/golden/` 기준 이미지와 비교하려면 `tools/ui-golden.sh build`를 실행하세요. 렌더링은 머신마다 달라 CTest와 CI에는 포함하지 않습니다.
의도한 UI 변경 후 기준 이미지를 갱신하려면 `./build/YinYengUIShot Tests/golden`을 실행하고 바뀐 PNG를 확인한 뒤 커밋하세요.

신호 흐름과 모듈 구조는 [`ARCHITECTURE.md`](ARCHITECTURE.md)를 참고하세요.

## 검증

2026-12-27 로컬 arm64 Release 빌드 기준 확인:

- CTest: 에디터 레이아웃 컨트랙트 포함 16개 중 16개 통과 (16 of 16 tests)
- `pluginval` strictness 10: VST3 및 AU 통과
- `auval`: AU 통과

이전 설치본이 실수로 테스트되지 않도록 AU 검사는 임시 서브타입으로 등록한 번들 사본에서 실행했습니다.
이 빌드에 대한 DAW 로딩 및 청취 테스트는 포함되지 않았습니다.
일자별 엔지니어링 기록은 [`TEST_REPORT.md`](TEST_REPORT.md)와 [`docs/validation/`](docs/validation/)에 있습니다.

## Rust 포팅 (진행 중)

`rust/`는 `Source/DSP`를 모듈 단위로 Rust로 포팅하는 작업입니다(완료: `LevelMatcher`, `OddOrderShaper`, `JilesAthertonTape`, `YangCompressor`). 아직 플러그인 본체에서는 사용하지 않습니다.
`-DYINYENG_DSP_RUST=ON` 옵션(cargo 필요)은 `yinyeng-dsp-ffi` 정적 라이브러리를 빌드하고 `YinYengRustParityTests`를 추가하여, C ABI와 C++ 클래스 간 출력 및 모든 상태 필드가 비트 단위로 일치하는지 검증합니다. Rust는 multiply-add를 퓨전하지 않으므로 이 테스트는 C++ 소스 사본을 `-ffp-contract=off`로 컴파일해 비교하며, 배포용 `YinYengDSP`는 clang 기본값을 유지합니다. `JilesAthertonTape`의 경우 해당 기본값과 포팅본의 차이는 합성 프로그램·톤·버스트 입력에서 -132 dBFS 미만이지만, 부호가 교차하는 반파장(sign-alternating half-wave) 입력에서는 최대 -34 dBFS까지 발생할 수 있습니다(테스트 헤더 참고).
Ninja 사용을 권장합니다. 기본 Unix Makefiles 제너레이터에서는 빠른 재빌드 후 패리티 테스트가 이전 Rust 정적 라이브러리를 링크하는 현상이 관찰되었습니다(make 3.81의 1초 타임스탬프 해상도 영향으로 추정).

```bash
cargo test --manifest-path rust/Cargo.toml
cargo clippy --manifest-path rust/Cargo.toml --all-targets -- -D warnings
cmake -S . -B build-rust -G Ninja -DCMAKE_BUILD_TYPE=Release -DYINYENG_DSP_RUST=ON
cmake --build build-rust --parallel && ctest --test-dir build-rust --output-on-failure
```

## 라이선스

YinYeng은 GNU Affero General Public License v3.0(AGPLv3) 라이선스를 따릅니다. 전문은 [LICENSE](LICENSE)를 참고하세요. JUCE 8은 AGPLv3 라이선스 하에 사용합니다. 서드파티 고지는 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)를 참고하세요.

## 알려진 제한 사항

- 로컬 빌드는 ad-hoc 서명만 적용되어 있으며, Apple Developer ID 서명이나 공증(notarization)은 없습니다.
- 명시된 최소 지원 버전은 macOS 11이지만, 위 검증은 macOS 15에서만 수행되었습니다.
- Windows 빌드는 테스트하지 않았습니다. 에디터 폰트는 플러그인에 포함되어 있으며, 포함된 글자 외의 문자는 시스템 대체 폰트로 표시됩니다.
- 스킨 선택은 에디터 창별로 적용되며 세션에 저장되지 않습니다.
- AAX는 포함되지 않습니다.
