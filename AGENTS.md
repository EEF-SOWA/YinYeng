# YinYeng

- `ARCHITECTURE.md`와 `README.md`가 구조·빌드 기준이다. DSP와 플러그인은 `Source/`, 검사는 `Tests/`, 품질 자료는 `quality/`와 `TEST_REPORT.md`에 있다.
- 빌드·회귀 검사는 README의 CMake 및 CTest 명령을 사용한다. 공유 DSP 코어는 `cmake/Platform.cmake`의 `EON_PLATFORM_REF`로 고정된 eon-platform에서 FetchContent로 가져온다.
- 측정 결과, DAW 로드, UI, 청취, 서명·공증은 별도 게이트다. `docs/`의 기존 증거와 설치 바이너리 SHA256을 유지한다.
