# YinYeng 개인용 DSP — 1차 후보 검증

상태: **오프라인 검사 통과 / 청취·실호스트 승인 대기**.

작업 브랜치는 codex/personal-dsp-quality다. DSP 후보 소스 커밋은
50cfd36ea53dbff29d4609951bd0224415ff088f이며, 기준 DSP는 0cf58b9다.
두 빌드는 Release arm64, 실제 사용된 JUCE 8.0.4, WDF ON이다.
CMake의 다운로드 fallback 태그 8.0.14와 실제 로컬 의존성을 혼동하지 않는다.

## 변경과 판정

배음 경로 low-pass cutoff만 15,000 → 12,000 Hz로 바꿨다.
dry 경로, 매크로 배음식, 회로 혼합비, 파라미터 ID는 동일하다.
앞서 시도한 전체 입력 DC blocker는 Mix=0/zero-macro 원음 보존을
깨뜨려 탈락시켰다. 기존 PluginTests/DSPTests를 원래대로 복구했다.

기준본과 후보 모두 VST3 빌드, CTest 9/9, AQG core를 통과했다.
비교·블라인드 팩 도구를 포함한 Python 검사는 51/51 통과했다.
VST3 코드 서명 검사는 ad-hoc 서명 검사이며 공증·DAW 실행을 뜻하지 않는다.
기준본은 moduleinfo.json이 서명 뒤에 추가된 것을 확인하여 번들 생성 완료 후
다시 ad-hoc 서명했다. 변경 전 실행 파일과 서명 리소스를 보존했으며
comparison.json에 전후 해시를 기록했다. 렌더러와 음악 파일은 그대로다.

## 같은 측정법으로 비교한 결과

48 kHz 합성 신호, Auto Gain off. 아래 alias 값은 선택된 folded-harmonic
성분의 추정치이며 모든 alias 에너지를 적분한 값은 아니다.

| 항목 | 기준본 | 12 kHz 후보 |
|---|---:|---:|
| Eco 최악 HF alias 추정 (dB) | -53.4469 | -58.4292 |
| Normal 최악 HF alias 추정 (dB) | -85.4568 | -86.3615 |
| High 최악 HF alias 추정 (dB) | -96.3541 | -96.6127 |
| 18/19 kHz IMD, Eco 최악 (dB) | -29.4717 | -32.5157 |
| 18/19 kHz IMD, Normal 최악 (dB) | -30.2086 | -33.3802 |
| 18/19 kHz IMD, High 최악 (dB) | -30.3304 | -33.5407 |
| 합성 스윕 최대 sample peak | 1.21881 | 1.21812 |

고역의 시험 잡음은 줄었지만 원음 대비 배음의 질감도 변한다. 청취 전에는
음질 우위나 후보 채택을 단정하지 않는다. Peak가 1보다 높으므로
이 측정 결과를 0 dBFS 무클리핑 보장으로 해석하지 않는다.

44.1/48/96 kHz × Eco/Normal/High의 zero-macro impulse 출력은
기준본과 후보가 샘플 단위로 동일했다. Peak 위치로 측정한 지연은 Eco
65샘플, Normal/High 64샘플이며, 이는 호스트 API의 보고 지연과 다른
측정이다. 기존 플러그인 테스트는 품질 모드 간 보고 지연 일치도 검사한다.

0.5 DC 입력의 마지막 1초에서 새로 생성된 잔류 DC 평균은 기준본
2.26e-6, 후보 2.50e-6이었다. 입력 DC가 출력에 남는 현상만으로
기존 배음 경로의 DC 차단 부재를 주장했던 이전 해석은 철회한다.

스테레오 10초를 각 모드에서 번갈아 렌더한 실행시간 중앙값 변화:
Eco +0.03%, Normal +0.14%, High -0.47%. 워밍업 후 각 3회이며
프로세스 시작과 파일 I/O를 포함한다. 실시간 callback/DAW CPU·드롭아웃
판정에 사용할 수 없다.

## 음악 비교 팩

BROKE O Lee 60초부터, PERKY 시도3 40초부터, Pain 50초부터,
SERO REBOUND 60초부터 각각 10초를 사용했다. 원본 파일 해시는 각 빌드의
real-listening-match.csv에 있다. 네 곡은 전체 녹음 발췌이며
보컬·드럼·악기 단독 스템의 별도 검증은 아니다.

High 품질 × Yin/Yang/balanced = 12쌍을 만들었다. 최종 PCM32 WAV에서:

- 기준본/후보 RMS 차이 최대 3.7e-9 dB
- ffmpeg loudnorm input_i로 측정한 integrated loudness 차이 최대 0.01 LU
- 두 채널을 함께 비교한 ±64샘플 correlation 검색의 최적 지연: 모두 0
- 공통 peak 여유를 적용했으며 final PCM 변환 전 클리핑/비정상 수치를 거절
- 이름과 좌우 배치는 익명화, private/key.json은 다운로드 ZIP에서 제외
- votes.tsv 응답 0개, candidate_adopted=false, objective_passed=false

원음 대체가 아닌 **기준 DSP와 후보 DSP 간 비교**다.
음량을 맞춘 차이 신호는 원 신호 RMS 대비 약 -69~-45 dB 범위였다.
수치가 작다는 사실은 어느 쪽이 듣기 좋다는 판정을 대신하지 않는다.
아이폰 청취는 참고용이며 최종 선택은 평소 모니터링 환경에서 한다.

## 산출물과 재현

로컬 보존 폴더:
Distribution/personal-review-2026-09-08-r1/

그 안의 baseline/과 candidate/에 각 VST3, 렌더러, 실제 DSP 소스 파일,
빌드 로그, AQG/CTest 결과, 전체 톤 스윕·IMD CSV와 음악 렌더가 있다.
comparison.json과 BUILD.json, SHA256.json을 함께 보관한다.

검증된 청취 ZIP:
Distribution/personal-review-2026-09-08-r1/YinYeng-listening-preview-verified.zip

실행 세션 및 비공개 key:
reaper/out/personal-preview-2026-09-08-r2/listening/

재현에는 Python, numpy, ffmpeg가 필요하다. 새 출력 폴더를 지정한다:

    PYTHONPATH=quality python3 -m unittest discover -s quality/tests
    python3 quality/personal_compare.py --root Distribution/personal-review-2026-09-08-r1 --out reaper/out/new-personal-preview

패키지 내부 SHA256.json과 ZIP CRC를 모두 확인했다. 최종 개인용 v1
설치 ZIP은 아니며 후보 VST3는 개발용 폴더에만 보존했다.

## 남은 작업

REAPER 7.79.0과 Ableton Live 12.4.5의 설치 버전을 확인했으나 Mac이
잠겨 있어 실제 로드/자동화/저장·재개/CPU 검증은 진행하지 못했다.
각 호스트의 세부 상태는 REAPER-VALIDATION.md와 LIVE-VALIDATION.md에 기록했다.

잠금 해제 후 기존 disposable A/B 컨트롤러 검사, 동일 최종 VST3로
두 호스트 검사, 평소 모니터링 환경의 12회 선호 응답을 진행한다.
확정은 기존 >=8 후보 선호, <=1 높은 확신의 기준본 선호 조건을 유지한다.
스킨 커밋 cd034d6 통합·개인 프리셋·최종 설치 ZIP은 아직 대기 중이다.
