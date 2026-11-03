# Ableton Listening Gate — 요약

생성일: 2026-09-18. 상세 계획은 `PLAN.md` 참조.

## 폴더 구조

```
Yin&Yeng/ableton/
  PLAN.md          ← 개발 계획 (마일스톤/검증 게이트/리스크)
  SUMMARY.md       ← 이 문서
  max/js/          ← M4L 디바이스 소스 위치
  out/             ← 런 출력 (gitignore 등록 완료)
```

## 현재 구현 상태

- `quality/ableton_lab.py`의 `listening-pack`과 `score-preferences`를 구현했습니다.
  세션 팩·익명 WAV·해시·투표 스키마는 `blind_session.py`를 재사용하고, Ableton 팩에서는
  REAPER 전용 `listen.lua`를 제외합니다.
- `max/YinYengBlindAB.maxpat`와 `max/js/blind_ab.js`의 로드·A/B·중지·이동·투표·재개·닫힘
  상태 골격을 추가했습니다. `polybuffer~`에는 `append`, `groove~`에는 버퍼명 `set`과
  `startloop`를 사용합니다.
- Ableton Live 번들에 포함된 Max 9.1.5에서 개발 패치를 열고, 공백 없는 임시 4-trial 팩으로
  Max `File` 읽기, 8개 WAV의 `polybuffer~` append, A/B 제어, `votes.tsv` 한 건 append를
  확인했습니다. 테스트 자동 박스와 임시 팩은 제거했습니다.
- Max 독립 실행 검증은 `.amxd`/Live 디바이스 검증과 다릅니다. Live에 실제 삽입한 M4L의
  파일 권한, 실제 오디오 청취, 12-trial 전체 투표 및 주관적 음질 판정은 아직 열려 있습니다.

## 핵심 결정 3가지

1. **재사용 범위가 큼** — `blind_session.py`의 세션 팩(익명 WAV +
   `session.json` + `votes.tsv` + `closed` 마커)은 이미 DAW 무관.
   REAPER 전용물은 `listen.lua` 컨트롤러뿐. **스코어링/감사 로직은
   변경 없이 재사용**, 컨트롤러만 M4L로 신규 작성.

2. **M4L audio effect 디바이스** — `polybuffer~`에 24개 익명 스템 로드 +
   `groove~` 재생. Live 트랜스포트/트랙과 무관하게 디바이스 내부에서
   동작 → 프로젝트 파일 생성 불필요, 파일명 UI 비노출.

3. **소스는 `.maxpat` 텍스트로 관리** — `.amxd`는 zip 바이너리라
   리뷰 불가. 개발 중엔 JSON 텍스트 패치로 버전관리, 배포 시 Live에서
   save-as `.amxd` 한 번 수행.

## 마일스톤 (각각 측정 게이트 포함)

| # | 작업 | 검증 |
| --- | --- | --- |
| 1 | `ableton_lab.py` 팩 빌더 | 팩 구조가 reaper 팩과 동일한지 |
| 2 | maxpat 골격 로드/재생/A-B | 수동 청감 확인 |
| 3 | 투표 기록 + closed 마커 | `score_session` 동일 파싱·스코어 |
| 4 | 재개 + 변조 감지 | 해시 reject 검증 |
| 5 | 프로토콜 문서 적응본 | 문서 완료 |

Max 9.1.5 독립 스모크에서 파일/버퍼/투표 경계까지 확인했지만, 위 마일스톤의
Live/M4L 실기 게이트를 통과한 것으로 간주하지 않습니다.

## 주요 리스크

- **M4L 파일 쓰기** — 절대경로 append/write가 Live 샌드박스에서
  허용되는지 마일스톤 1에서 최우선 실기 검증. 불가 시 저장 다이얼로그
  경유 또는 일괄 덤프 폴백.
- **키 포커스** — `key` 오브젝트는 디바이스 선택 시에만 동작 → 모든
  키 동작에 버튼 병행.
- **블라인드 강도** — Live는 파일명이 보이는 환경 → 디바이스가
  session.json을 내부에서만 읽고 UI에 trial ID만 표시하는 것으로 보완.
  오퍼레이터/청감자 분리 규칙은 프로토콜 그대로.
