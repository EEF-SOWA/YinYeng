# Eco 티어 표기 정직성 — 2026-10-24

브랜치 `feat/quality-upgrade-eco-sync`, 기준 커밋 `3f7a961`, 빌드 디렉터리 `/tmp/yy-eco-build`.
범위: `Source/PluginEditor.cpp` 툴팁, `README.md`, `ARCHITECTURE.md`, `Tests/EditorContractTests.cpp`, `docs/plans/2026-10-24-eco-tier-decision.md`.
DSP, 파라미터 ID, 프리셋, 스킨, 아티팩트 바이너리는 바꾸지 않았다.

## 1. 결론 요약

- 세 티어는 같은 엔진을 돌리고, 오버샘플링 스테이지 수(1/2/3)만 다르다.
- 1 kHz 구동 톤의 배음비는 세 티어가 측정 바닥까지 같다.
- 정현파 이득은 모든 측정 주파수에서 세 티어 모두 1.000 ± 0.006이다.
- 티어 간 차이는 안정된 파형의 서브샘플 위상이다. 주파수 응답 기울기가 아니다.
- CPU는 Eco 21.0배, Normal 10.7배, High 5.5배 실시간이다. Eco는 Normal의 약 절반, High는 Normal의 약 두 배다.
- 세 티어의 보고 지연은 같다(경로별 보상 지연으로 교차 최대값에 맞춤).
- 옛 툴팁 "trade CPU for oversampling headroom and alias rejection"은 제품이 실제로 내는 차이를 약속하지 않으므로 교체했다.

## 2. 측정 환경과 방법

- 렌더러: 이 작업용 빌드 `/tmp/yy-eco-build/YinYengQualityRender` (`YINYENG_RENDER_PLUGIN=1`, 실제 `YinYengAudioProcessor`에 `quality` 파라미터를 넣고 `prepareToPlay`).
- DSP 전용 빌드: `/tmp/yy-eco-dsp` (`-DYINYENG_BUILD_PLUGIN=OFF`), 비트 동일성 교차 확인용.
- 분석 규칙: 기준 주파수는 창 길이(2초 = 96 000 샘플)의 정수 주기인 주파수만 쓴다. 짧은 창에서 톤이 창 경계와 어긋나면 피크 표본이 두 번째 로브에 떨어져 이득이 낮게 읽힌다. 스펙트럼은 창(해닝) DFT와 정수 주기 주파수로만 판정한다.
- 렌더 출력은 32비트 float WAV(포맷 태그 3)다. `wave` 모듈로는 열리지 않으므로 numpy `frombuffer(raw[44:], dtype='<f4')`로 읽었다.

## 3. 배음 구조 (1 kHz, 진폭 0.3, yin = yang = 0.9, 48 kHz)

| 차수 | Eco | Normal | High |
|---|---:|---:|---:|
| H1 | 0.0 | 0.0 | 0.0 |
| H2 | −32.0 | −32.0 | −32.0 |
| H3 | −41.2 | −41.3 | −41.4 |
| H4 | −65.6 | −65.5 | −65.6 |
| H5 | −77.1 | −73.3 | −71.7 |
| H6 | −85.6 | −85.9 | −85.8 |

세 티어의 배음 서열이 같다. H5에서 5.4 dB 차이가 있으나 절대값이 −72 dB 이하이고 H1 대비 저역이므로 티어별 음색 차이로 보지 않는다.
정현파를 넣었을 때의 잔류는 세 티어 모두 −144 dBc 이하이고, 세 티어를 가르는 고유 왜곡은 측정되지 않았다.

## 4. 정현파 이득과 안정 위상

- 같은 톤의 창 DFT(해닝, 6 000 / 12 000 / 1 000 Hz)는 세 티어에서 모양과 크기가 수치적으로 같다. 톤 주변 5개 빈의 크기는 [0.0833, 23996, 47992, 23996, 0.0833], 위상은 정확히 180° 교대다.
- 이득(진폭 대비 창 피크, 진폭 0.01로 출력 상한 아래에서 측정)을 보면 티어별 차이가 눈에 띈다.

| 주파수 | Eco | Normal | High |
|---:|---:|---:|---:|
| 1 000 | 1.000 | 1.000 | 1.000 |
| 4 000 | 1.000 | 0.964 | 0.987 |
| 6 000 | 1.000 | 0.924 | 0.981 |
| 8 000 | 1.002 | 1.000 | 0.972 |
| 9 000 | 1.000 | 0.982 | 0.999 |
| 9 600 | 1.001 | 0.952 | 1.001 |
| 12 000 | 1.000 | 0.706 | 0.928 |
| 16 000 | 1.000 | 0.868 | 0.979 |
| 18 000 | 1.000 | 0.925 | 0.979 |
| 20 000 | 1.000 | 0.964 | 0.994 |

- 같은 톤의 창 DFT 크기는 1.000이다. 그러므로 위 낮은 값은 레벨 손실이 아니라 파형 피크가 서브샘플만큼 옮겨간 결과다. 같은 조건을 세 번 다시 렌더해도 값이 같아(6 kHz Normal 0.9237 세 번, 8 kHz Eco 0.866, 12 kHz Normal 0.7059) 결정적이지만, 스펙트럼이 그대로이므로 "주파수 응답 dB"로 읽으면 안 된다.
- 따라서 사용자에게 표현할 문장은 "음색과 배음은 세 티어가 같다"까지다. "Eco가 20 kHz까지 평탄하다" 같은 주장은 하지 않는다.

## 5. 비트 동일성

| 호스트 레이트 | Eco | Normal | High |
|---:|---|---|---|
| 44 100 | 별개 | 별개 | 별개 |
| 48 000 | 별개 | 별개 | 별개 |
| 96 000 | 별개 | 별개 | 별개 |
| 192 000 | 별개 | 별개 (High와 동일) | 별개 |

- 플러그인 렌더러(vocal 픽스처, SHA-256 앞 16자리)에서 세 티어는 44.1/48/96 kHz에서 모두 서로 다르고, 192 kHz에서만 Normal = High다. `ARCHITECTURE.md`의 192 kHz 수렴 문장과 일치한다.
- DSP 전용 빌드에서는 같은 픽스처가 세 티어 모두 비트 동일하다. 즉 티어 간 차이는 코어 DSP가 아니라 플러그인 래퍼의 오버샘플러와 보상 지연 경로에서 나온다.
- 따라서 "Eco와 Normal은 비트 동일하고 CPU만 같다"는 전제는 실측으로 재현되지 않는다. 둘 다 CPU가 다르고(Normal이 약 두 배) 렌더도 다르다.

## 6. CPU

정식 플래그(`--input-db 0 --mix 1 --output-db 0 --auto-gain false --bypass false`), 정현파 800 Hz 진폭 0.5, 48 kHz, 512 샘플 블록, 100초 렌더, 티어별 3회.

| 티어 | 3회 소요(초) | 실시간 배수 | Normal 대비 |
|---|---|---:|---:|
| Eco | 4.76 / 4.73 / 4.75 | 21.0배 | 약 1/2 |
| Normal | 9.26 / 9.42 / 9.30 | 10.7배 | 1배 |
| High | 18.26 / 18.23 / 18.19 | 5.5배 | 약 2배 |

읽기 전용 참조 빌드 `/tmp/q-gate`에서 같은 프로토콜을 반복하면 Eco 9.58배 / Normal 10.00배 / High 5.15배였다. 그 빌드는 저장소 루트의 미커밋 WIP를 포함하므로 DSP 기준선으로 쓰지 않았고, CPU 교차 확인에만 인용한다.

## 7. 문서와 트리 불일치

- `ARCHITECTURE.md`(수정 전): "eco swaps stage 0 for the cheaper 51-tap set via ecoStage0". 실제로는 `Source/PluginProcessor.cpp:20`의 `const bool ecoStage0 = stages == 1;` 때문에 1 스테이지 경로만 51-tap 뱅크를 고르고, 살아 있는 배선 `QualityPath ecoPath { 1 }; normalPath { 2 }; highPath { 3 };`(`Source/PluginProcessor.h:149-152`)에서 Eco가 바로 그 1이다. 결과적으로 Eco도 44.1/48 kHz에서 71-tap 스테이지 0을 쓴다. 51-tap 뱅크는 잠들어 있다.
- 2인자 생성자 `QualityPath(std::size_t stages, bool useEcoStage0 = false)`(`Source/PluginProcessor.h:118`)와 `useEcoStage0` 멤버(:126)는 호출부가 없다. 이번 작업에서 지우지 않고 열린 결정으로 남겼다.
- `TEST_REPORT.md` 107–116행은 `testQualityTierLabelFollowsHostRate`와 192 kHz "HIGH = NORMAL" 라벨 규칙을 서술하지만, 그 테스트와 로직은 트리에 없다(`grep` 0건). 과거 기록으로 남기고 이번 변경으로 새로 추가하지 않았다.

## 8. 변경 내용

- `Source/PluginEditor.cpp`: 품질 콤보박스 툴팁을 "All three modes run the same engine; ... ECO: one half-band stage, about half the CPU of NORMAL. ... Tone and harmonics measure the same in all three; all three report the same latency and none of them changes the character of the sound."로 교체. 왜 그런지, 그리고 어디에 근거가 있는지 주석으로 남겼다.
- `Tests/EditorContractTests.cpp`: `testQualityCopyDescribesTheMeasuredTiers()` 추가. 툴팁이 비어 있지 않은지, 옛 문장("trade CPU for oversampling headroom"), "voicing", "alias", "character than" 주장이 없는지, "same engine" / "oversampled" / "same latency" / 배음 동일 문장이 있는지, 콤보박스가 ECO/NORMAL/HIGH 세 항목인지 검사한다.
- `README.md`: 제품 목록 문장을 오버샘플링 깊이 설명으로 교체하고 결정 기록을 링크.
- `ARCHITECTURE.md`: 51-tap 문장 수정, `ecoStage0` 잠들어 있음 명시, "세 티어가 같은 음색"으로 읽히던 시간 상수 문단을 시간 상수 한정으로 좁힘, 실측 요약 블록 추가.
- `docs/plans/2026-10-24-eco-tier-decision.md`: 결정 기록.

## 9. 검증 명령과 결과

```sh
cmake --build /tmp/yy-eco-build                      # exit 0
cd /tmp/yy-eco-build && ctest --output-on-failure    # 12/12 passed, 16.80 s
/tmp/yy-eco-build/YinYengEditorContractTests         # PASS: editor contract

cd /tmp/yy-wt-eco-sync && PYTHONPATH=tools/audio-quality-gate/src /usr/local/bin/python3 \
  -m aqg run --config quality/aqg.toml --suite core \
  --build-dir /tmp/yy-eco-build --report-dir /tmp/yy-eco-aqg-report
# AQG PASSED, 13 checks (revision 3f7a96132098)

/Users/sungha/.local/bin/pluginval --strictness-level 10 --skip-gui-tests \
  --validate /tmp/yy-eco-build/YinYeng_artefacts/Release/VST3/YinYeng.vst3 --output-dir /tmp/yy-eco-pv
# SUCCESS (exit 0)
/Users/sungha/.local/bin/pluginval --strictness-level 10 --skip-gui-tests \
  --validate /tmp/yy-eco-build/YinYeng_artefacts/Release/AU/YinYeng.component --output-dir /tmp/yy-eco-pv
# SUCCESS (exit 0)
```

## 10. 미수행

- DAW 로드 확인(Logic / REAPER / Ableton) — 미수행.
- `auval` — 설치된 AU가 아니라 이 작업용 빌드 산출물에도 돌리지 않았다. 미수행.
- 서명·공증 — 미수행. 이번 범위 밖.
- 청취 게이트(TOP-TIER-SOUND-PROGRAM.md) — `Source/DSP/**`를 바꾸지 않았고 들리는 차이도 바꾸지 않으므로 예약하지 않았다. 표기 변경만으로 들리는 결과가 달라지지 않는다고 판단한 근거는 위 3–5절 계측이다.
- 앨리어싱 배제량을 티어별 dBc로 인용하는 것 — 정식 렌더러로 재현 가능한 수치를 얻지 못해 미수행으로 남긴다. 초기 시험에서 나온 dBc 값들은 창/피크 표본 문제로 재현되지 않았다.
- `ecoPath{2, true}` 배선이나 Eco 티어 폐기 — 범위 밖. 열린 결정으로 남김.
- Windows / Intel 빌드 — 미수행.
