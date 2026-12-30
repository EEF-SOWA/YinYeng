# Yin & Yeng test report

## 2026-12-31 — EONA / audio.eon.yinyeng ID Migration, Reinstall & Host Gates

- 제조사 코드(`Eons` → `EONA`), 번들 ID(`com.eonaudio.yinyeng` → `audio.eon.yinyeng`), 패키지 ID(`com.eonaudio.yinyeng.plugins` → `audio.eon.yinyeng.plugins`) 및 AQG 프로젝트/어댑터 ID를 일괄 정렬하고 `build-v018`을 재빌드해 ad-hoc 서명 후 `~/Library/Audio/Plug-Ins/`에 재설치했다.
- 설치본 및 빌드 바이너리 SHA256 일치:
  - VST3: `f5100efcba3c7fcdf9cc205699bd74c30cdd3473e80cc7e7c655b83923b414e5`
  - AU: `af4a42bbc9c71ab6c4a497904f7631539f2a15f221d8c8085cab8c62077e83bd`
- 게이트 결과: `codesign --verify --deep --strict` VST3·AU 통과, `pluginval --strictness-level 10` VST3·AU 통과(AU `Current program is -1` 경고 유지), `auval -v aufx Yy01 EONA` 통과(`AU VALIDATION SUCCEEDED.`), `linecheck` 및 `linecheck --ui` VST3·설치된 AU 모두 `LINECHECK PASSED (0 failed, 0 not verified)`(레이턴시 51샘플, 오디오 스레드 할당 0회, 24/24 프로그램 정상, VST3/AU 잔차 `-183.2 dB`/`-171.6 dB`, VST3 UI `820x560 resizable`, AU UI `820x560 fixed`), `build-v018` CTest 13/13 통과(`33.42 sec`), `tools/ui-golden.sh build-v018` 7/7 통과(`differing=0`).
- 미검증: 실제 DAW 로드 및 프로젝트 저장·재오픈, Developer ID 서명·공증, Windows 빌드·DAW 테스트, 사람 청취.

## 2026-12-31 — Repository Cleanup & Dead-Code Removal

- 미사용 Rust 포팅 워크스페이스(`rust/`, `Tests/RustParityTests.cpp`, CMake `YINYENG_DSP_RUST`/Corrosion, CI Rust 스텝)와 `Source/`에서 참조하지 않던 `eon-platform` 의존성(`cmake/Platform.cmake`, `Tests/EonCoreTests.cpp`, `YINYENG_HAVE_EON_DSP`)을 제거했다.
- `Source/`·`Tests/`의 호출자 0건 데드코드(`LevelMatcher::sampleRate`, `HarmonicEngine` 1인자 `process`/`evaluateDrift`·쓰기 전용 계수 6개·`cachedSmoothMag`/`cachedOddFund`, `AdaaTables` 1인자 래퍼 4개, `PluginProcessor::getUndoManager`, `QualityPath::compensationSamples`, `YinYengMeter` 미사용 `isOutput` 인자, `EditorLayout::stageArea`/`meterCaptionRow`, 미사용 `#include` 4건)를 정리했다.
- 오프라인 연구·청취 스크립트(`ableton/`, `quality/` 미연동 스크립트·매니페스트), 낡은 에이전트·기획 문서(`.impeccable.md`, `.continuity/`, `.codex/skills/`, `docs/plans/`, `docs/superpowers/`, `docs/ALGORITHM_ROADMAP.md`, `docs/harmonic-engine-v2/`, `docs/global-audio-quality-gate/`), 폐기 시안 이미지(`docs/ui-skins/`), 로컬 찌꺼기(`build-rust/`, `build-dsp*`, 로컬 WAV 덤프)를 정리했다. `docs/validation/`, `docs/sound-quality-review/` 텍스트·CSV 증거, `docs/INSTALL.txt`, `docs/yinyeng-ui.png`는 유지했다.
- 회귀 검증: `build-v018` CMake 재구성·빌드(신규 경고 0건), CTest 13/13 통과(`18.75 sec`, exit `0`), `tools/ui-golden.sh build-v018` 7/7 통과(`differing=0`, exit `0`), `golden_compare.py --selftest` 통과, `tools/audio-quality-gate/tests` 13/13 통과, `quality/tests` 22/22 통과, 읽기 전용 독립 리뷰 완료.

## 2026-12-31 — Preset & Undo Second-Pass Hardening

- `deleteUserPreset()`가 디스크 `.yypreset` 삭제에 실패할 때 세션 내장 `PRESETS` 사본과 선택을 보존하도록 순서를 바꿨다. `writePresetAtomically()` 임시 파일 확장자를 `.tmp`로 분리해 다른 인스턴스의 `*.yypreset` 스캔·정리 루프에 노출되지 않게 했다.
- `QUALITY`를 `juce::ParameterAttachment`(`dontSendNotification`)로 전환해 호스트 자동화가 진행 중인 노브 드래그 Undo를 자르거나 취소·경계 키 조작 뒤 자동화가 Undo에 들어가는 문제를 막았다. 포커스된 `RotarySlider` 화살표 키도 드래그 중이 아닐 때 `ScopedDragNotification`으로 Undo를 기록한다.
- `PresetBrowser`는 `refreshSelection()` 전후로 `userPresetListGeneration`(`release`/`acquire`, `presetStateLock` 내부 갱신)을 동기화하고, `readUserPresetSnapshot()`/`loadPresetSnapshot()`으로 저장 원본 기준의 수정 점을 계산하며, `loadUserPreset()`의 누락 속성 폴백을 기본값으로 통일했다. `toggleABSlot()`은 `userPresetName`도 비우고, `setStateInformation()`은 내장 `PRESETS` 우선 확인 후 락 밖에서 `presetFileNameFor()` 직접 조회로 디스크를 검사한다. 미사용 `factoryPresetGeneration`을 제거했다.
- 회귀 검증: `build-v018` CTest 14/14 통과(`15.32 sec`, exit `0`), `tools/ui-golden.sh build-v018` 7/7 통과(`differing=0`, exit `0`), `git diff --check` 통과, 독립 코드 리뷰 2라운드 통과.

## 2026-12-31 — Preset and Undo Review Fixes

- 사용자 프리셋 저장은 임시 파일에 쓴 뒤 내용을 검증하고 교체한다. 저장 실패 시 기존 파일·세션 목록·브라우저를 바꾸지 않고 오류 대화상자를 표시한다. 세션에 포함된 동명 프리셋을 디스크 복사본보다 먼저 읽고, 다른 인스턴스가 저장한 프리셋은 팝업 메뉴를 열 때 다시 읽는다. 다른 인스턴스가 선택된 프리셋을 지우면 오래된 선택을 지운다.
- 노브·토글·QUALITY는 각 파라미터만 Undo/Redo하고, 프리셋 선택·수정 기준은 스냅샷 Undo에 함께 넣었다. 드래그 중 상태 복원은 진행 중인 기록을 무효화한다. 사용자 프리셋 선택은 세션 상태에 저장하고 유효한 경우에만 복원한다. 클립보드는 표시 형식과 별도로 정밀도를 유지한다.
- 불필요한 DSP `analogFinish` 상태를 제거했고, 두 README의 사용자 프리셋 경로를 실제 경로(`~/Library/EON Audio/YinYeng/Presets`)에 맞췄다.
- 회귀 검증: `build-v018` CTest 14/14 통과(`13.92 sec`, exit `0`), `tools/ui-golden.sh build-v018` 7/7 통과(`differing=0`, exit `0`).

## 2026-12-30 — Commercial-Grade Upgrade

상용 UX·안정성 마감 작업을 `1bff6c4` 기준으로 반영했다. 공개 APVTS 파라미터 ID·순서·범위·기본값, `aufx Yy01 Eons`, `com.eonaudio.yinyeng`, 기존 XML 상태 키(`PARAMETERS`, `PARAM`, `PRESETS`, `PRESET`, `selectedFactoryPreset`, `factoryPresetApplied`)는 유지했다.

### 주요 변경

- DSP: `ANALOG`(`analogFinish`) 토글에 스무딩(`analogFinishSmoother`, `finishActive`)을 추가하고 scalar/NEON 경로와 무음 스킵 경로를 정렬해 클릭 없는 전환을 검증했다.
- 프로세서: `%`/`dB` 파라미터 포맷·파싱(`AudioParameterFloatAttributes`, `-0.0 dB` 방지), APVTS와 분리된 메시지 스레드 전용 `UndoManager`(`SnapshotUndoAction`/`ParameterUndoAction`, `pendingUndoClearGeneration`), `A/B` 비교·복사(`<AB_COMPARE>`), 창 크기 기억(`editorWidth`/`editorHeight`), `.yypreset` 디스크 전역 사용자 프리셋(저장·덮어쓰기·삭제, `YINYENG_USER_PRESET_DIR` 지원 및 테스트용 `none`), `Default (Init)`(bypass 유지)을 추가했다.
- UI: 벡터 `juce::Path` 아이콘 기반 헤더 캡슐(`‹ | PRESET | ›`, `SAVE`, `↩ | ↪`, `A/B | →`, `BYPASS`), 프리셋 수정 표시 점, 다크 테마 `AlertWindow`, 미터 `+12/0` 간격 보호 및 클릭 홀드 초기화, `RotarySlider` `Alt+클릭` 초기화·우클릭 메뉴, `Cmd+Z`/`Shift+Cmd+Z`/`Ctrl+Y` 단축키를 반영했다. 골든 이미지 7장 및 `docs/yinyeng-ui.png`를 갱신했다.

### 검증 결과

| 검증 | 결과 |
|---|---|
| `build-v018` CTest | 14/14 통과 (`19.82 sec`, exit `0`) |
| `build-rust` CTest (`-DYINYENG_DSP_RUST=ON`) | 15/15 통과 (`24.63 sec`, exit `0`) |
| `tools/ui-golden.sh build-v018` | 7/7 통과 (`differing=0`, `worst_delta=0`, exit `0`) |
| `codesign --verify --deep --strict` (VST3/AU ad-hoc) | 통과 (exit `0`) |
| `pluginval --strictness-level 10` VST3 | `SUCCESS` (exit `0`) |
| `pluginval --strictness-level 10` AU | `SUCCESS` (exit `0`; `!!! WARNING: Current program is -1... Is this correct?`) |
| `auval -v aufx Yy01 Eons` | `AU VALIDATION SUCCEEDED.` (exit `0`) |
| `linecheck` (빌드 VST3 & 설치된 AU) | `LINECHECK PASSED (0 failed, 0 not verified)` (exit `0`, WARN 0건) |
| `linecheck --ui` (빌드 VST3 & 설치된 AU) | `LINECHECK PASSED (0 failed, 0 not verified)` (exit `0`, WARN 0건) |
| 독립 코드 리뷰 (`git diff 1bff6c4`) | Critical 1건(`UndoManager` APVTS 레이스) 및 Should-fix 7건 수정 후 재확인 완료 |
| 시각 UI 루브릭 검수 (7장) | `4.67/5.0` (Hierarchy 5, Legibility 5, Consistency 4, Material & detail 5, State feedback 4, Identity 5) |

주요 `linecheck` 수치:

- 레이턴시: VST3/AU 모두 `reported 51, impulse peak at 51 samples`
- 오디오 스레드 할당: VST3/AU 모두 `0 allocations across 100 blocks`
- 리콜·바이패스·크로스 포맷 잔차: recall `-171.6 dB`, bypass `-183.2 dB`, VST3 vs AU default `-183.2 dB` / changed `-171.6 dB` (limit `-80.0`)
- CPU (`48 kHz/64`): VST3 mean `0.4%` p99 `0.5%`, AU mean `0.4%` p99 `1.4%` (`linecheck --ui` 실행 시 VST3 mean `0.5%` p99 `1.6%`, AU mean `0.4%` p99 `0.6%`)
- 프로그램·UI: `24/24 programs finite, restored 0`; VST3 `820x560 resizable` (`820x560 .. 1025x700`, restored `820x560`), AU `820x560 fixed`

설치 및 바이너리 SHA256 (`build-v018`과 `~/Library/Audio/Plug-Ins/` 일치):

- VST3: `aa7ea12a8c333f77f137664fc087c390278f80c24ab4d9cbfc6714f1107a3d5c` (백업: `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3.old-20261230-111449`)
- AU: `56f8ef709459c887368c9c9935f8952dbfc41fd23fbcbe068ebeae2907fcf28e` (백업: `~/Library/Audio/Plug-Ins/Components/YinYeng.component.old-20261230-111449`)

참고 및 미검증 항목:

- `build-v018/final-build.log` 경고 27건은 기존 `chowdsp_wdf`, `PluginProcessor.h:27:80`, `PluginEditor.h:60:28` 경고만 확인됐다.
- 소소한 비차단 잔여 사항: 호스트 바이패스는 스위치 성격을 유지해 Undo 대상에서 제외; `deleteDialog`는 프리셋 스텝 시 자동 닫히지 않음; `820x560`에서 wordmark-seal 간격 `5 px`(`980`/`1180`은 `9 px`); `PRESET` 캡션이 `<` 위 좌측 정렬; `bypass.png`에서 활성 `AUTO GAIN` 테두리가 밝게 유지됨.
- 미수행/미검증: 실제 DAW 로드 및 프로젝트 저장·재오픈, Apple Developer ID 서명·공증, Windows DAW 테스트, 사람 청취, hover/focus/clip 인터랙션 스크린샷, `linecheck`의 `Not covered` 범위. `rust/` 변경이 없어 `cargo test`/`cargo clippy`는 이번 최종 라운드에서 재실행하지 않았다.

## 2026-09-02 — Global Audio Quality Gate MVP

YinYeng 전용 테스트 코드를 복사하지 않고 다른 오디오 프로젝트에서도 재사용할 수 있는
독립 Python package `tools/audio-quality-gate/`와 프로젝트 adapter `quality/`를 추가했다.
AQG core는 YinYeng source를 import하지 않으며 JSON + IEEE float32 WAV process protocol로
제품 DSP와 분리된다. `doctor`, `plan`, `run`, `report` 및 canonical JSON, Markdown, JUnit
출력을 구현했다.

| 검증 | 결과 |
|---|---|
| AQG package unit/E2E | 8/8 통과 |
| 공백 + `&` 프로젝트 경로 E2E | 통과 |
| 의도적 RED threshold | `FAILED` 검출 |
| dependency-free zipapp | `/tmp/aqg-global`, `aqg 0.1.0` 실행 통과 |
| WDF ON AQG core | 13/13 required checks 통과 |
| WDF ON native CTest import | 4/4 통과 |
| WDF OFF AQG core | 13/13 required checks 통과 |
| WDF OFF native CTest import | 4/4 통과 |
| missing renderer taxonomy | `BLOCKED` / overall `INCOMPLETE` 확인 |

WDF ON 주요 metric은 YIN H3/H2 `98.824`, YANG H2/H3 `577.608`, harmonic density
quiet/medium/loud `0.012781/0.047521/0.219694`, transient attack/sustain density ratio
`0.863880`, low/presence residual RMS `0.008095/0.073408`이다. WDF OFF도 같은 gate를
통과했다.

WDF ON fresh configure는 실행 환경의 DNS 차단으로 dependency clone에 실패했다. 기존
검증 cache의 정확한 고정 commit
`43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`를 확인한 뒤 source override로 재현했다.

검증 산출물:

- WDF ON: `/tmp/yinyeng-aqg-on-cached.FhjBWM/final-report/`
- WDF OFF: `/tmp/yinyeng-aqg-off.0ykpKK/final-report/`

미구현/미수행: 별도 글로벌 저장소 추출, FFT alias·latency·performance analyzer,
preset matrix, artifact/서명 검사, pluginval, auval, UI/DAW/청취. AQG core pass는 이
후속 증거를 의미하지 않는다.

## 2026-09-02 — Harmonic Engine V2 Phase 1-3

레벨에 따라 배음 밀도가 뒤집히던 원인을 수정하고, chowdsp_wdf 기반의
even-symmetric 단일 다이오드 residual을 YANG에 25% 혼합했다. 원래 단일 다이오드
출력은 odd 성분도 포함하므로 `(f(x)+f(-x))/2` 투영으로 공개 계약(YANG=짝수)을
보존했다. 외부 dependency는 commit
`43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`에 고정했고 BSD-3-Clause 고지를
`THIRD_PARTY_NOTICES.md`에 추가했다.

또한 raw Chebyshev의 선형항이 중간 레벨 기본음을 상쇄하던 경로를 cubic/quintic
residual로 교체하고, 최대 drive를 7x에서 3.5x로 낮췄다. harmonic density는
입력 amplitude 0.05/0.25/0.80에서 0.0128/0.0475/0.2197로 단조 증가한다.
transient 제어는 fast/slow 차이를 레벨 정규화하고 harmonic input만 최대 87% 보호해
attack/sustain residual density 0.0371/0.0430을 기록했다.

| 검증 | 결과 |
|---|---|
| WDF ON DSP Release CTest | 4/4 통과 |
| WDF OFF fallback DSP Release CTest | 4/4 통과 |
| Universal-2 VST3/AU/Standalone 빌드 | 통과 |
| 산출물 아키텍처 | arm64 + x86_64 확인 |
| VST3 ad-hoc codesign strict verify | 통과 |
| 전체 Release CTest | 8/8 통과 |
| 48/192 kHz transient timing invariance | 통과 |
| WDF digital silence/even symmetry/non-finite containment | 통과 |
| 14 kHz alias probe (Eco/Normal/High) | 1.024e-2 / 2.016e-5 / 9.708e-6 |
| 96-preset core render, WDF ON/OFF | 1.64s / 1.22s real (단일 실행, 약 35% overhead) |

전체 검증 빌드: `/tmp/yinyeng-full-v2.xFg8fk/build`

미수행: 설치, pluginval, auval host discovery, Developer ID 서명/공증, 실제 DAW
로딩 및 A/B 청취. Phase 4 멀티밴드와 Phase 5 triode/neural 제품 통합은 청취 및
reference-data gate 전까지 보류한다. 위 core render 시간은 동일 머신 단일 실행이며
실제 DAW 세션의 CPU 사용률을 뜻하지 않는다.

## 2026-09-01 — 메인 체크아웃 완성 검증

메인 브랜치에 상용 리디자인 구현을 통합하고, 기존 메인 WIP는 `stash@{0}`
(`pre-yinyeng-completion-main-wip`)로 보존했다. 로컬 JUCE 8.0.4와 앰퍼샌드가 없는
임시 소스 심볼릭 링크에서 Release 빌드를 재현했다.

| 검증 | 결과 |
|---|---|
| 코어 클린 빌드 (`YINYENG_BUILD_PLUGIN=OFF`) | 통과 |
| JUCE Release 전체 빌드 (VST3/AU/Standalone) | 통과 |
| 전체 CTest | 8/8 통과 |
| VST3 `moduleinfo.json` 이름/버전/카테고리 검사 | 통과 |
| VST3/AU/Standalone 아키텍처 | Universal 2 (`arm64` + `x86_64`) |
| `codesign --verify --deep --strict` | VST3 통과(ad-hoc), AU/Standalone 미서명 |

재현에 사용한 검증 산출물:

`/tmp/yinyeng-final-main.Cj8nWG/build/YinYeng_artefacts/Release/`

해당 폴더에는 `VST3/YinYeng.vst3`, `AU/YinYeng.component`,
`Standalone/YinYeng.app`이 있으며 VST3 manifest SHA-256은
`6986f95b4c339d907282279eec8d0af4a4017fd0be5af32fc657b362862ab38c`이다.
설치·Developer ID 서명·공증·pluginval·실제 DAW/AU host scan은 수행하지 않았다.

## 2026-08-30 — 상용 안정성 하드닝 재검증

### 코드 변경

- YANG 기본값에서 디지털 무음이 발생하지 않도록 짝수 배음 생성 경로를 교정하고,
  비유한 입력은 재귀 상태에 들어가기 전에 무음으로 격리했다.
- `LevelMatcher` 에너지 누적을 `double`로 승격해 큰 유한 샘플이 영구적인 `Inf` 보상을
  만들지 않게 했고, 스테레오 링크 에너지를 파형 합이 아닌 채널 전력 평균으로 계산해
  위상에 따른 볼륨 착시를 제거했다.
- Yin/Yang·입력·믹스·출력 파라미터를 10 ms 무할당 스무더로 처리하고, envelope/low-pass
  계수를 `prepare` 시 캐시해 steady-state 오디오 콜백의 반복 `exp` 계산을 제거했다.
  dB→gain `pow`도 trim 값이 바뀔 때만 다시 계산한다. DC pole은 41.66 ms 시간상수로
  샘플레이트에 맞춰 계산한다.
- 호스트 bypass를 공개 `bypass` 파라미터에 연결하고 `reset()`에서 DSP 경로·지연·히스토리·
  품질 전환·미터를 초기화했다. bypass 전환은 상관 신호에서 unity가 유지되는 선형 램프를 쓴다.
- 품질 변경 prime은 전체 입력 히스토리를 재생하지 않고 최신 준비 블록 1개로 제한했다.
  따라서 전환 콜백은 최대 prime 1회 + 현재 블록 1회로 bounded 된다.
- VST3 fast-scan 메타데이터를 보존하도록 `VST3_AUTO_MANIFEST TRUE`를 유지하고,
  JUCE helper의 앰퍼샌드 경로 제약을 피하는 out-of-tree Release 경로를 사용한다.
  최종 `Contents/Resources/moduleinfo.json` 존재 여부는 별도 CTest로 검사한다.

### 검증 결과

| 검증 | 명령/환경 | 결과 |
|---|---|---|
| 코어 DSP CTest | `build-core`, `ctest --test-dir build-core --output-on-failure` | 4/4 통과 |
| 플러그인 계약 회귀 | `./build-plugin-contract/YinYengPluginTests` | 통과 — host bypass/reset, 무음, 위상, 품질 전환 계약 포함 |
| 품질/호스트 매트릭스 | `YinYengPluginTests` — 44.1/48/96/192 kHz × 32/64/1024, mono 96 kHz | 통과 — 유한 출력·동일 latency |
| Release 포맷 빌드 | JUCE 8.0.4, `/private/tmp/yinyeng-hardening-804`, `cmake --build ... --target YinYeng_All` | 통과 — VST3/AU/Standalone 생성 |
| Release CTest | `ctest --test-dir /private/tmp/yinyeng-hardening-804 --output-on-failure` | 8/8 통과 |
| UIShot | CTest가 생성한 `uishots-ctest` 3종 | 통과 — 기본/최소/최대 크기 PNG 생성, `view_image` 육안 확인 |
| VST3 manifest | `YinYengVST3Manifest` CTest | 통과 — `Contents/Resources/moduleinfo.json` 존재·비어 있지 않음 |
| ad-hoc 코드 검증 | `codesign --verify --deep` | VST3 통과. AU/Standalone은 JUCE linker ad-hoc 서명의 resource-envelope 오류로 실패 |
| targeted AU validator | `auval -v aufx Yy01 Eons` | 실패 — AU를 시스템 Components 경로에 설치하지 않아 Component를 찾지 못함 |

JUCE 8.0.14는 이 머신에 checkout이 없어 해당 버전 configure는 수행하지 못했고,
설치·Developer ID 서명·공증·`pluginval`·실제 DAW/AU host scan은 아직 수행하지 않았다.
현재 Release 산출물은 검증용 ad-hoc 상태이며 배포 승인으로 간주하지 않는다.

## 2026-08-29 — 태극 마크로 노브 블렌드 (A2+A1 시각 통합)

### 배경

사용자가 A2(독립 로터리 두 개, DSP 계약 유지)를 인터랙션으로 확정한 뒤 "섞어보"라며
A1(전체가 하나로 살아 움직이는 느낌)의 시각적 통합을 위임. DSP 계약상 yin/yang은
독립 float(0~1) 매크로로 남아야 하므로(프리셋 예: Odd Ritual yin=0.91/yang=0.06),
A1의 단일 회전 병합은 배제. A3(태극 곡선 위 점 직접 드래그)는 JUCE 표준 키보드 넛지·
더블클릭 리셋·자동화 컨텍스트 메뉴·툴팁을 희생하므로 배제. 대신 중앙 태극 엠블럼과
동일한 콤마(comma) 패스를 두 노브 표면에 얹어 "노브 두 개 + 중앙 엠블럼"이 하나의
태극 문양 조각으로 읽히도록 하고, 콤마의 밝기가 각 노브의 실시간 값에 반응하게 만들어
A1의 "살아있는 유기체" 느낌을 시각적으로만 결합했다.

### 변경 사항 (Source/PluginEditor.cpp)

- `buildYinComma()` 분리 — 중앙 엠블럼(`drawTaiji`)과 노브 페이스가 공유하는 콤마 경로
- `drawTaiji()`에 `yinLevel`/`yangLevel` 파라미터 추가 — 중앙 엠블럼의 눈이 실제 매크로
  값에 비례해 밝기·크기 반응
- `YinYengLookAndFeel::drawRotarySlider()`에 태극 콤마 워시 추가 — YIN 노브는 중립 방향,
  YANG 노브는 180도 대칭 회전, 알파값이 `sliderPos`(0~1)에 비례해 밝아짐. 값 트랙·틱
  링·포인터·중앙 텍스트보다 아래 레이어에 그려 기존 요소를 가리지 않음
- `emblemRepaintArea()` / `repaintEmblem()` 추가 + 두 매크로 슬라이더의
  `onValueChange` 연결 — 코드 리뷰 지적에 대한 실측 재검증 결과 확인된 결함 수정.
  중앙 태극 엠블럼은 에디터 자신의 `paint()`에서 두 노브 사이 간격에 그려지는데,
  JUCE의 `Component::internalRepaint`는 자식이 무효화한 사각형만 부모로 전파하므로
  (`juce_Component.cpp:1595`) 슬라이더 어태치먼트만으로는 엠블럼 영역이 갱신되지 않았다.

### 검증 결과

| 검증 | 명령 | 결과 |
|---|---|---|
| YinYengUIShot 재빌드 | `cmake --build build-plugin-contract --target YinYengUIShot --parallel 4` | 통과, 경고 없음 |
| 코어 CTest | `ctest --test-dir build-core --output-on-failure` | 4/4 통과 |
| UI 렌더 (기본값 0%/0%, 3사이즈) | `YinYengUIShot uishots` (820×560/980×640/1180×760) | 통과 — 콤마 워시가 트랙·틱·포인터·라벨과 겹치거나 클리핑되지 않음, `view_image`로 육안 재확인 완료 |
| UI 렌더 (비대칭값 YIN 82%/YANG 35%, 임시 검증 후 원복) | `Tests/UIShot.cpp`를 `setValueNotifyingHost()`로 임시 패치 → 별도 폴더에 렌더 → 육안 확인 → `git diff Tests/UIShot.cpp`로 원복 검증 | 통과 — 값이 높을수록 콤마가 뚜렷해지는 반응성 확인, 코드는 완전히 원복(diff 없음) |
| 엠블럼 무효화 실측 (수정 전) | 임시 `CachedComponentImage` 프로브로 무효화 사각형 기록, yin 파라미터를 `setValueNotifyingHost(0.85)`로 변경 | **결함 확인** — 무효화된 영역은 슬라이더(74,102,368,368)와 미터뿐, 엠블럼 간격(442,102,96,368)은 한 번도 무효화되지 않음 |
| 엠블럼 무효화 실측 (수정 후) | 동일 프로브 재실행 | 통과 — `442 102 96 392` 사각형이 값 변경마다 무효화됨 |
| 회귀 테스트 승격 | `YinYengEditorContractTests`에 `testMacroChangesInvalidateTheTaijiEmblem()` 추가 | 통과. 수정을 일시 제거한 음성 대조에서 `FAIL: changing yin did not invalidate the taiji emblem area` (exit 1)로 결함을 실제로 검출함을 확인 |

`Tests/UIShot.cpp`와 `Tests/RepaintProbe.cpp`는 검증 전용 임시 코드였으며 모두
원상 복구·삭제되었다(`git status`에 잔여물 없음).

정정: 이전 판의 "실시간 반응 검증 완료" 표현은 과했다. `createComponentSnapshot(..., true, ...)`은
부모 전체를 강제로 다시 그리므로 스크린샷만으로는 무효화 결함을 잡을 수 없다. 실시간 반응은
위의 무효화 실측과 새 회귀 테스트로 별도 검증했으며, 스크린샷은 레이아웃·클리핑 증거로만 취급한다.

검증용 임시 렌더 폴더는 삭제되었고, `uishots/`에는 기본값(0%/0%) 상태의
최종 스크린샷 3장만 최신 상태로 재생성되어 있다.

전체 JUCE 플러그인(VST3/AU) 빌드·설치·pluginval·실제 DAW 로딩 검증은 이번 순수
시각 블렌드 작업 범위에서는 다시 수행하지 않았다 (2026-08-28 항목의 전체 빌드 결과 참고).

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
