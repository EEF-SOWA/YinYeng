# Ableton Live validation — PARTIAL

실제 Ableton Live 12 Suite에서 후보 VST3를 로드했지만, 최종 채택 게이트는 아직
통과하지 않았다. 이 기록은 로드/UI/기본 호스트 상태와 미실행 항목을 분리한다.

## 실행 정보

- 실행 시각: 2026-09-15 (KST, 추가 게이트 수행)
- 앱: `/Applications/Ableton Live 12 Suite.app`
- 버전: `12.4.5 (2026-08-19_225ce5e356)`
- 테스트 세트: 복구된 빈 세트에서 저장한 `/tmp/yinyeng-live-test-20260915 Project/yinyeng-live-test-20260915.als`
- 샘플레이트: `48.0 kHz`
- 후보 번들: `Distribution/personal-review-2026-09-13-r2/candidate/YinYeng.vst3`
- 후보 실행 파일 SHA-256: `369f88f6c1851e35a21e2b85301f80fd372a806684cd0859f449dc09f09e2a18`
- 검증 checkout HEAD(문서 기록 기준): `bd8c5b0`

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

## 추가로 확인한 호스트 게이트

로드 직후 파라미터를 펼쳐 Live의 호스트 노출 상태를 확인했다.

- `Automation Arm`을 On으로 전환한 뒤 `Yin Curve`를 호스트 슬라이더로
  `0.50 → 0.6181102`(`0.62` 표시)로 변경하고, 다시 Automation Arm을 Off로
  복귀했다. 이는 자동화 입력 경로와 파라미터 노출을 확인한 것이며, 재생 중
  클립에 실제 자동화 레인을 기록한 증거는 아니다.
- 디바이스 Activator를 `On → Off → On`으로 전환했다. Off 상태에서 호스트가
  노출한 파라미터 텍스트 필드가 disabled가 되고, On 복귀 후 다시 enabled가
  되는 것을 확인했다.
- `Save Live Set As…`로 임시 세트를 저장한 뒤 Live를 종료하고 같은 `.als`를
  다시 열었다. 재오픈 후 `YinYeng` 디바이스, 펼쳐진 파라미터, `Yin Curve`
  값 `0.6181102`/`0.62`, 48 kHz가 유지됐다. 저장/재개 상태 복원은 통과했지만,
  재오픈 시 플러그인 전용 floating window 토글은 Off로 돌아와 별도 UI 토글
  상태까지 보존된 것은 아니다.
- 재오픈 후 CPU meter는 3%였고 overload marker는 비활성으로 보였다. 이는
  빈 세트에서의 재오픈 직후 단일 관측이다.

## 아직 실행하지 않은 게이트

- 오디오 입력 재생 및 실제 출력 청취
- 재생 중 실제 오디오 클립/Arrangement에 자동화 레인을 기록하고 재생하는 것
- quality/oversampling 모드의 음질·CPU 비교
- 44.1/48/96 kHz 및 실제 버퍼 크기별 재생
- Live의 reported latency/PDC 확인
- 장시간 CPU/드롭아웃 측정
- 12쌍 익명 청취 투표 및 후보 채택 판정

따라서 현재 상태는 `Ableton Live: load/UI partial pass`이며, 후보 채택이나
음질 우위를 의미하지 않는다. REAPER 기록도 별도 게이트로 유지한다.
