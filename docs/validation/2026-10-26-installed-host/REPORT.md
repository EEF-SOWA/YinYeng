# 설치본 VST3 봉인 수정과 Ableton Live 실재생 게이트

- 작성: 2026-10-26
- 대상 트리: `feat/ui-hardware-polish` @ `617f717` + 미커밋 작업 트리(두 파일 + 회귀 검사 1건)
- 빌드: Release universal(`arm64;x86_64`), Ninja, `/tmp/yinyeng-release-20261026`
- 측정 머신: Apple M1 Ultra, macOS 15.7.9
- 호스트: Ableton Live 12 Suite 12.4.5 (build `2026-08-19_225ce5e356`), PID 54213
- REAPER는 사용하지 않았다. IOTA Train at Home은 실행 상태 그대로 두었다.

이번 회차의 목적은 두 가지다. 하나는 실제 설치본 VST3가 호스트에 거부되던 원인을 고치고 봉인을 검증하는 것, 다른 하나는 고친 빌드를 설치한 뒤 Live가 그 바이너리를 로드해 실제 클립 신호를 처리하는지 확인하는 것이다. 음질 판정과 배포 서명은 이번 범위가 아니다.

## 1. 결론

1. **원인은 서명 뒤에 쓰이는 VST3 manifest였다.** Live는 번들 봉인이 깨진 플러그인을 거부한다. JUCE의 ad-hoc 서명 단계가 먼저 끝나고 그 뒤에 `moduleinfo.json`이 생성되면서 `_CodeSignature`가 낡은 상태로 남았다.
2. **빌드 단계에서 봉인을 다시 맞추도록 고쳤다.** VST3·AU 타깃의 POST_BUILD에서 JUCE의 `checkBundleSigning.cmake`를 한 번 더 실행하고, `Tests/VerifyVST3Manifest.cmake`에 `codesign --verify --deep --strict` 검사를 추가해 회귀를 자동 검사로 잡는다.
3. **고친 빌드를 설치했고 Live가 로드했다.** 설치된 VST3·AU 바이너리 SHA256이 빌드 산출물과 각각 일치하고, 두 번들 모두 `codesign --verify --deep --strict`가 통과한다. Live 로그에 VST3 프로세서 로드와 생성이 남았다.
4. **실제 클립이 재생됐다.** 트랙 6 클립이 `playing`, `Transport.Play=1`이었고, 재생 중 CPU 미터는 5–6 %, 트랙·Main 피크는 −8.93 dB였다.
5. **편집기 콤보의 `NORMAL` 표시는 버그가 아니다.** 그 캡처는 Live가 아니라 별도로 떠 있던 standalone 인스턴스이고, 팩토리 프리셋 `Presence`가 `quality=1(Normal)`을 지정한다. Live 인스턴스는 Quality `High`(정규화 1.0)를 보고한다. 호스트가 파라미터를 직접 쓸 때 콤보가 따라가는지 확인하는 회귀 검사를 `Tests/EditorContractTests.cpp`에 추가해 통과시켰다.
6. **아직 "상용 출시 준비 완료"가 아니다.** 실제·블라인드 청취, Developer ID 서명·공증, 장시간·다중 인스턴스 안정성, 96 kHz 이상에서의 실제 호스트 재생이 남아 있다.

## 2. 게이트

| 게이트 | 방법 | 결과 |
|---|---|---|
| Release 빌드 | `cmake` + Ninja, `CMAKE_OSX_ARCHITECTURES=arm64;x86_64` | PASS, `lipo -archs` = `x86_64 arm64` |
| CTest | `ctest --output-on-failure` | 12/12 PASS, 17.47 s (수정된 회귀 검사 포함) |
| VST3 manifest·봉인 검사 | CTest `YinYengVST3Manifest` | PASS, `VST3 bundle seal verified` |
| pluginval VST3, GUI 제외 | strictness 8, 설치 번들 | SUCCESS |
| pluginval VST3, GUI 포함 | strictness 8, 설치 번들 | SUCCESS, 16 s |
| pluginval AU, GUI 포함 | strictness 8, 설치 컴포넌트 | SUCCESS, 18 s |
| `auval` | `auval -v aufx Yy01 EEFL` | `AU VALIDATION SUCCEEDED.` |
| 서명 봉인(수동) | `codesign --verify --deep --strict` | VST3·AU 모두 PASS |
| Live 로드 | Live 로그 + AX | PASS, `TrackView.Device[0]` = YinYeng, Activator On |
| 실제 재생 | 클립 launch, AX | PASS, `playing`, `Transport.Play=1` |
| CPU | Live Performance Impact Meter | 5–6 % 표시 |
| 피크 | 트랙·Main 피크 미터 | −8.93 dB / −8.93 dB |
| 편집기 팝업 상호작용 | AX | **미수행**(팝업이 AX로 열리지 않음) |
| 청취 | — | **미수행** |

CTest 12개: `YinYengQualityFixtureTests`, `YinYengQualityOrdering`, `YinYengQualityOrdering96k`, `YinYengDSPTests`, `YinYengLevelMatcherTests`, `YinYengFactoryPresetTests`, `YinYengPresetRenderTests`, `YinYengEonCoreTests`, `YinYengPluginTests`, `YinYengEditorContractTests`, `YinYengUIShot`, `YinYengVST3Manifest`.

## 3. 원인과 수정

JUCE의 Xcode 빌드 단계는 번들을 ad-hoc 서명한 뒤 `moduleinfo.json`을 쓴다. manifest가 서명 이후에 추가되므로 `Contents/_CodeSignature/CodeResources`에 그 파일이 없고, 봉인이 깨진다. Live는 이 상태의 VST3를 로드하지 않는다.

수정은 두 곳이다. `CMakeLists.txt`는 VST3·AU 타깃에 POST_BUILD로 `checkBundleSigning.cmake`를 다시 실행해 manifest가 모두 쓰인 뒤 최종 봉인을 만든다. `Tests/VerifyVST3Manifest.cmake`는 manifest 존재·Category 확인에 이어 `codesign --verify --deep --strict`를 실행해, 같은 문제가 다시 생기면 CTest가 실패하게 한다. 두 단계 모두 idempotent라 반복 실행해도 결과가 같다.

## 4. 바이너리 식별

| 역할 | 경로 | SHA256 |
|---|---|---|
| 빌드 VST3 | `/tmp/yinyeng-release-20261026/YinYeng_artefacts/Release/VST3/YinYeng.vst3` | `b35eb7d5…301a` |
| 설치 VST3 | `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` | `b35eb7d5…301a` |
| 빌드 AU | `/tmp/yinyeng-release-20261026/YinYeng_artefacts/Release/AU/YinYeng.component` | `91aed053…c3b4` |
| 설치 AU | `~/Library/Audio/Plug-Ins/Components/YinYeng.component` | `91aed053…c3b4` |

전체 해시는 아래 `SHA256SUMS.txt`에 있다. 이번 증거는 **설치본 자체**를 검증한 것이며, Live가 매핑한 Mach-O 경로가 설치 번들이라는 점을 AX와 해시로 확인했다.

설치 시점(2026-10-26 16:14:58)에 새 `.bak`을 만들지 않았다. 남아 있는 YinYeng 백업은 2026-10-23 폴더이고 그 안의 바이너리는 2026-10-10 빌드(`162ed3e4…6723`)다. 직전 설치본으로의 즉시 롤백은 `git`에서 이전 커밋을 다시 빌드·설치하는 편이 확실하다.

## 5. 호스트 환경

| 항목 | 값 |
|---|---|
| 샘플레이트 / 버퍼 | 48 000 Hz / 512 samples |
| 템포 / 박자 | 96 BPM / 4/4 |
| 전역 퀀타이즈 | 1 Bar |
| 테스트 클립 | 20 s, 48 kHz, 16-bit, stereo, SHA256 `63214c3e…ff37` |
| Set | `Untitled`(저장하지 않음) |

1 Bar 퀀타이즈 때문에 클립을 launch해도 곧바로 `playing`이 되지 않는다. 이번에도 launch 후 수 초 뒤에 상태가 바뀌었다.

## 6. 로드와 실제 재생

Live 로그에 VST3 프로세서 로드가 남아 있다.

```text
16:15:59.842  VST3: plugin processor successfully loaded: EEF LABs 'YinYeng' v0.1.0 (cid: {56535459-7930-3179-696E-79656E670000})
16:15:59.843  VST3: Created: YinYeng
16:17:52.030  VST3: plugin processor successfully loaded: EEF LABs 'YinYeng' v0.1.0 (cid: {56535459-…})
16:17:52.031  VST3: Created: YinYeng
```

AX에서 트랙 6의 `TrackView.Device[0]`이 YinYeng, Device Activator On, Quality 슬라이더 `Value 1 / Details High`, Program `Presence`, Input `−0.00 dB`, Mix `1.000`, Auto Gain `On`이었다. 클립은 `playing`, `Transport.Play=1`이었고 트랙과 Main 피크가 모두 −8.93 dB를 가리켰다. Playback CPU 미터는 관측 구간에서 5–6 %였고 Overload 지시등은 점등되지 않았다.

로그에 남은 `VST3: couldn't get controller state of YinYeng: not implemented`는 VST3 `IComponent::getState` 경로를 JUCE가 구현하지 않아 생기는 안내다. Live는 프로세서 상태로 Set을 저장·복원하므로 이번 재생에는 영향이 없었다. 이 항목을 별도 게이트로 검증하지는 않았다.

`evidence/live12-vst3-quality-high.png`는 Live 창 전체화면 캡처다. 장치 패널의 Quality가 `High`, Yin/Yang이 0.000, Mix 1.000이고 트랜스포트가 진행 중인 상태가 보인다. 이 캡처와 함께 떠 있던 편집기 창의 `NORMAL` 표시는 standalone 인스턴스이며 Live 인스턴스의 값이 아니다(§7).

## 7. 편집기 콤보 표시와 회귀 검사

`NORMAL` 표시를 조사한 결과, 편집기 콤보와 호스트 값이 어긋난 것이 아니었다. 화면의 편집기는 Live에 붙은 인스턴스가 아니라 별도 standalone 인스턴스였고, 그 인스턴스에는 팩토리 프리셋 `Presence`가 적용돼 `quality=1(Normal)`이었다. Live 쪽 인스턴스는 `Value 1`(정규화 1.0, 목록상 High)을 보고했다.

같은 상황이 다시 의심되지 않도록 `Tests/EditorContractTests.cpp`에 호스트가 파라미터를 직접 쓸 때 콤보 선택이 따라가는지 확인하는 검사를 추가했다. `quality`에 Normal을 쓰면 선택 ID가 2, Eco를 쓰면 1이어야 한다. CTest에서 통과한다.

## 8. 재현 명령

```bash
ln -sfn "<repo>" /tmp/yinyeng-src
cmake -S /tmp/yinyeng-src -B /tmp/yinyeng-release-20261026 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build /tmp/yinyeng-release-20261026
ctest --test-dir /tmp/yinyeng-release-20261026 --output-on-failure

pluginval --strictness-level 8 --validate-in-process --skip-gui-tests \
  --output-dir /tmp/yinyeng-val-20261026 --verbose \
  ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3
pluginval --strictness-level 8 --validate-in-process \
  --output-dir /tmp/yinyeng-val-20261026 --verbose \
  ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3
pluginval --strictness-level 8 --validate-in-process \
  --output-dir /tmp/yinyeng-val-20261026 --verbose \
  ~/Library/Audio/Plug-Ins/Components/YinYeng.component

auval -v aufx Yy01 EEFL
codesign --verify --deep --strict ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3
```

Live 쪽은 설치 번들을 스캔한 뒤 VST3 인스턴스를 트랙 6에 올리고, `YinYeng Test/tone20s-48k-20261026.wav`를 같은 트랙에 배치해 재생했다. 측정 후 트랜스포트와 클립을 정지해 두었다.

## 9. 미수행과 한계

- **실제 청취·블라인드 청취를 하지 않았다.** 음색·아티팩트 판정은 이 보고서 범위 밖이다.
- **Developer ID 서명·공증을 하지 않았다.** 이번 봉인은 ad-hoc 서명 기준이다.
- **공식 Steinberg VST3 SDK validator를 돌리지 않았다.** pluginval만 사용했다.
- **장시간·다중 인스턴스 스트레스와 드롭아웃 측정을 하지 않았다.** 20초 클립 재생이 전부다.
- **96 kHz 이상에서 실제 호스트 재생을 하지 않았다.** 48 kHz 단일 설정이다.
- **편집기 팝업을 AX로 조작하지 못했다.** UI 상호작용 검증은 스크린샷 수준이다.
- CPU·피크는 Live 표시값이며 스무딩이 있고 인스턴스 단위 비용이 아니다.
- Set을 저장하지 않았으므로 저장·재로드 복원은 이번 회차에서 다시 확인하지 않았다(이전 회차 증거는 `2026-10-24-ableton-host`에 있다).

## 10. 증거 파일

| 파일 | SHA256 |
|---|---|
| `evidence/live12-vst3-quality-high.png` | `7bfe7849be2bd583e346c367a2f5aeac2019070549c8e97507f703c8120e1863` |
| `evidence/vst3-gui.log` | `177329bcfb14cd648e38da58a285bf6cafb6f51276aecf76f521be5d094b8d26` |
| `evidence/vst3-nogui.log` | `ecd7af912b519288b3ad9c0153994b132d55b55945808e31b83aac7c1ca556d9` |
| `evidence/au-gui.log` | `137e1ebfcc7e1bf904024104d34bf7a4d0b06e1a523a1ea5c8d69ca8457d7439` |
| `evidence/auval.log` | `20669026d45b85fbb3fb6e5ed492616055e37c95d2f2660c54be4247fe660d6b` |
