# YinYeng

- `ARCHITECTURE.md`와 `README.md`가 구조·빌드 기준이다. DSP와 플러그인은 `Source/`, 검사는 `Tests/`, 품질 자료는 `quality/`와 `TEST_REPORT.md`에 있다.
- 빌드·회귀 검사는 README의 CMake 및 CTest 명령을 사용한다. 공유 DSP 코어는 `cmake/Platform.cmake`의 `EON_PLATFORM_REF`로 고정된 eon-platform에서 FetchContent로 가져온다.
- 측정 결과, DAW 로드, UI, 청취, 서명·공증은 별도 게이트다. `docs/`의 기존 증거와 설치 바이너리 SHA256을 유지한다.
- 코드 리뷰는 `CODE_REVIEW.md`의 tier 규칙을 따른다. 티어 A(`Source/DSP/**`)는 승인 2건이 필요하고, 모든 PR은 증거 블록(명령 + 결과 + 미수행 목록)을 채워야 한다. 티어가 섞인 브랜치는 리뷰 전에 분리한다.
- 게이트 임계값 변경(`quality/aqg.toml` 등)은 사유·측정 근거를 PR에 명시하고 품질 툴링 오너의 추가 승인을 받는다.
- 음질 관련 변경은 `docs/sound-quality/TOP-TIER-SOUND-PROGRAM.md`의 청취 게이트를 예약하거나 보류 오너·일자를 PR에 기록한다.
