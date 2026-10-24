# PR 증거 블록 — alias 주파수 스캔 (티어 E)

이 파일은 `.github/pull_request_template.md`의 증거 블록을 이 브랜치에 맞게 채운 것이다.
PR 본문에 그대로 붙여 넣는다.

## 무엇이 바뀌었나

공식 alias 게이트는 probe 주파수의 단일 bin만 보고 harmonic_limit이 32라서, yin 계열 보이싱의
alias 바닥이 입력 주파수에 따라 흔들리는 폭을 볼 수 없다. 이 브랜치는 그 흔들림을 재는
report-only 스캔 도구 `quality/alias_scan.py`와 테스트를 추가한다. DSP·파라미터·프리셋·음색,
`quality/aqg.toml` 임계값, 기본 코어 스위트는 바꾸지 않았다.

## 티어

- [x] E — 품질 툴링

건드린 최고 티어: **E**

## 공개 계약

- [x] 공개 파라미터 ID / 범위 / 기본값 변경 없음
- [x] 프리셋 인덱스·값 변경 없음
- [x] 보고 지연 변경 없음
- [x] 상태 직렬화 왕복 확인 — 해당 없음(플러그인 코드 미변경)

## 증거 블록

| 게이트 | 명령 | 결과 |
|---|---|---|
| 전체 Release 빌드 | `cmake --build /tmp/q-scan-gate --parallel` | 208/208 성공 (<code>/tmp/q-scan-gate</code>, Release) |
| CTest | `ctest --test-dir /tmp/q-scan-gate --output-on-failure` | **12/12 Passed** (20.80 s) |
| AQG core | `aqg run --suite core` | **PASSED** (<code>/tmp/q-scan-gate-aqg/report.md</code>) |
| pluginval | `pluginval --strictness-level 10 --skip-gui-tests` VST3 | **SUCCESS** (자체 빌드 VST3, /tmp/q-scan-gate) |
| auval | `auval -v aufx Yy01 EEFL` | 설치된 AU 대상 실행 금지 — 미수행 |
| 품질 pytest | `cd quality && /usr/local/bin/python3 -m pytest tests -q` | 107 passed, 18 subtests passed |
| alias 스캔 테스트 | `pytest tests/test_alias_scan.py -q` | 31 passed |
| 주파수 스윕 | `alias_scan.py --renderer /tmp/q-gate/YinYengQualityRender` | 252행 |

A/B 티어 음질 측정 (지표, 이전 → 이후, 프로브 + 샘플레이트):
플러그인 바이너리를 바꾸지 않았으므로 A/B 대상이 아니다. 대신 기존 빌드
`/tmp/q-gate/YinYengQualityRender`를 읽기 전용으로 사용해 측정 조건별 절대값을 기록했다.
- `alias_sum_dbc` 최악: yin-hot / amp 0.8 / 11 kHz / 44100 Hz / Normal = **-48.71 dBc**
- 제안 임계값 -50.7 dBc 기준 위반 2건 (11 kHz / 44100 Hz / Eco·Normal)
- 전체 252행 중앙값 -68.71 dBc

미수행 (명시할 것 — 침묵은 "미실행"으로 간주):
- `quality/aqg.toml` 임계값 변경 — 품질 툴링 오너 승인 대상, 이번 범위 밖
- `auval` — 설치된 AU 대상 실행 금지 규칙에 해당
- 192 kHz, yang-only 렌더 — 지정 스캔 범위 밖
- A/B 청취 판정 — 별도 청취 게이트
- 실기기 / DAW 로드 — 별도 게이트

## 회귀 테스트

- [x] 이 변경 없이는 실패하는 테스트를 추가했다.

`test_sum_uses_magnitude_squared_not_magnitude`는 알려진 -40 dBc 스퍼를 **절대 레벨**로
검사한다. 에너지 합(크기 제곱)을 `h1`으로 나누는 잘못된 분모 규약을 쓰면 값이 H1 레벨만큼
(이 조건에서 약 1.9 dB) 어긋나므로 실패한다. 이 규약은 실제로 탐색용 oracle
`/tmp/yinyeng-bins/alias_truth.py`에서 발견됐다.

`test_fold_count_matches_the_exploration_oracle`는 fold 모델이 oracle과 같은 38개 fold를
채점한다는 점을, `test_fold_frequencies_are_deduplicated`는 fold 중복 제거를 고정한다.

## 티어별 체크리스트 — E — 품질 툴링

- [x] AQG 코어가 제품 비의존 유지 — `alias_scan.py`는 `sound_review`의 렌더/읽기 헬퍼만 쓴다
- [x] **임계값 변경 선언**: 이번 변경은 **임계값을 바꾸지 않는다**.
      `quality/aqg.toml` 무변경, 기본 코어 스위트 무변경.
      `PROPOSED_THRESHOLD_DBC = -50.7`는 `enforced = false`인 제안값이며
      품질 툴링 오너(CODEOWNERS `/quality/` @seeeungha) 승인 전에는 어떤 게이트에서도 강제하지 않는다.
      지표 의미 변경 없음.
- [x] **측정창이 기본파 정수 주기**: 아니다. 이 스캔은 4-term Blackman-Harris 창을 쓴다.
      -92 dB 사이드로브로 소수 주기 누설을 억제하는 것이 이 도구의 설계 근거이며,
      창 오프셋 ±4096 샘플에서 alias_sum 산포가 0.18 ~ 0.71 dB로 유계임을 측정했다.
      정수 주기 창을 쓸 수 없는 이유는 8.5 ~ 11.5 kHz 스윕 전체에서 주기가 샘플 수와
      정확히 맞지 않기 때문이다.
- [x] 새 규칙이 일부러 망가뜨린 입력에서 실패함을 증명 — 스퍼 주입 테스트
      (`with_spur` 계열, -48.9 dBc 스퍼가 전 레이트·전 창 길이에서 -48.9 dBc로 복원됨),
      그리고 임계값 판정 방향 테스트(-55 dBc 바에서 3건 위반, -45 dBc 바에서 통과, -70 dBc 바에서 전 행 위반)

## 문서

- [x] `TEST_REPORT.md`에 날짜 항목 추가 (기존 항목 전부 보존, 추가만: +46행 / -0행, "미수행" 포함)
- [x] `docs/validation/2026-10-24-alias-frequency-scan/REPORT.md` 추가
- [x] `ARCHITECTURE.md` — 구조·지연·계약 변화 없음
- [x] `README.md` — 빌드·타깃 변화 없음
- [x] `THIRD_PARTY_NOTICES.md` — 새 의존성 없음

## 음색 영향

- [x] 없음 — 측정 도구만 추가했고 오디오 경로를 건드리지 않았다.
