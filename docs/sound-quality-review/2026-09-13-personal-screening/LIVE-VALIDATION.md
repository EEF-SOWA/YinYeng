# Ableton Live validation — PARTIAL

실제 Ableton Live 12 Suite에서 후보 VST3를 로드했지만, 최종 채택 게이트는 아직
통과하지 않았다. 이 기록은 로드/UI/기본 호스트 상태와 미실행 항목을 분리한다.

## 실행 정보

- 실행 시각: 2026-09-14 (KST)
- 앱: `/Applications/Ableton Live 12 Suite.app`
- 버전: `12.4.5 (2026-08-19_225ce5e356)`
- 테스트 세트: 복구된 빈 `Untitled` Live Set
- 샘플레이트: `48.0 kHz`
- 후보 번들: `Distribution/personal-review-2026-09-13-r2/candidate/YinYeng.vst3`
- 후보 실행 파일 SHA-256: `369f88f6c1851e35a21e2b85301f80fd372a806684cd0859f449dc09f09e2a18`
- 검증 checkout HEAD(문서 기록 기준): `b1ceeb74080725949cb2014f3faf676104f397b2`

Live Plug-Ins 설정에서 시스템 VST3 폴더를 일시적으로 끄고, 위 후보 디렉터리만
Custom VST3 Folder로 지정한 뒤 스캔했다. 검색 결과에 `YinYeng` 2개 항목이 남아
있었지만, 선택 후 Return으로 MIDI 트랙에 한 개 디바이스가 생성됐다. Live의
접근성 트리에서 다음을 확인했다.

- 트랙 디바이스: `YinYeng`
- 디바이스 활성화: On
- 플러그인 창 표시 토글: On
- CPU meter: 3%
- Overload indicator: 비활성 상태
- 디바이스 상세 컨테이너 및 X-Y 컨트롤이 생성됨

이것은 후보 VST3가 Live에서 로드되고 기본 디바이스 UI가 호스트에 등록됐다는
증거다. CPU 값은 빈 테스트 세트에서의 단일 시점 관측이며, 지속 부하·드롭아웃
성능 증거가 아니다.

## 아직 실행하지 않은 게이트

- 오디오 입력 재생 및 실제 출력 청취
- 파라미터 자동화, bypass/quality 전환, 상태 변경 저장·복원
- 44.1/48/96 kHz 및 실제 버퍼 크기별 재생
- Live의 reported latency/PDC 확인
- Live Set 저장 → 닫기 → 재개 후 파라미터/플러그인 복원
- 장시간 CPU/드롭아웃 측정
- 12쌍 익명 청취 투표 및 후보 채택 판정

따라서 현재 상태는 `Ableton Live: load/UI partial pass`이며, 후보 채택이나
음질 우위를 의미하지 않는다. REAPER 기록도 별도 게이트로 유지한다.
