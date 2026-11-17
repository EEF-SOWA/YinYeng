# Ableton Listening Gate — 개발 계획

REAPER 블라인드 청감 게이트를 Ableton Live 12 Suite + Max for Live로 포팅.
날짜: 2026-09-22. 상태: 팩 빌더·Max 컨트롤러 구현 및 Max 9.1.5 독립 스모크 통과; Live/M4L 실기 게이트 대기.

## 목표

`ableton/LISTENING_PROTOCOL.md`의 청감 계약(12 트라이얼, 익명 A/B, 잠긴 투표,
8/12 수용 규칙)을 Live 환경에서 동일하게 수행. 세션 팩과 스코어링은 기존
파이프라인을 **변경 없이** 재사용한다.

## 핵심 분석 — 무엇이 재사용되고 무엇이 새로 만들어지나

`quality/blind_session.py`의 세션 팩은 이미 DAW 무관:

- `make_blind_session`: 스템 검증(PCM 형식/프레임 일치, RMS/LU 델타 ≤0.05dB/0.2LU),
  익명 복사 `audio/tNN-A.wav`·`tNN-B.wav`, `session.json`(공개),
  `private/key.json`(슬롯 맵 + SHA256), `votes.tsv` 헤더 생성
- REAPER 전용물은 컨트롤러 사본 `listen.lua` 한 파일뿐
- `score_session`: `closed` 마커 + votes.tsv 검증 + 오디오/세션/투표 해시 +
  슬롯 디코딩 → `score_preferences` (≥8 candidate, ≤1 confidence-3 baseline,
  objective_passed)

따라서 포팅 범위 = **컨트롤러(M4L 디바이스) + 팩 빌더의 컨트롤러 복사 단계**.
스코어링/감사 로직은 손대지 않는다.

## 폴더 구조

```
Yin&Yeng/ableton/
  PLAN.md                  ← 이 문서
  LISTENING_PROTOCOL.md    ← 프로토콜 적응본 (M4L 조작 절차)
  max/
    YinYengBlindAB.maxpat  ← 컨트롤러 패치 (JSON 텍스트, 리뷰 가능)
    js/blind_ab.js         ← 상태머신 + 파일 IO (Max js)
  out/                     ← gitignore 대상, 런 출력
Yin&Yeng/quality/
  ableton_lab.py           ← 팩 빌더 CLI (reaper_lab.py 미러)
```

## M4L 디바이스 설계

**형태**: M4L audio effect. 오퍼레이터가 빈 Live Set의 마스터(또는 전용) 트랙에
배치. 트랜스포트·트랙·클립과 무관하게 디바이스 내부에서 스템 재생 —
Live 프로젝트 비의존.

**오디오**: `polybuffer~` 하나에 트라이얼별 A/B 24개 익명 WAV 로드 →
`groove~`(loop on) → `plugout~`. 재생은 디바이스 내부 클럭,
Live 트랜스포트 무관.

**스위칭 의미론** (listen.lua와 동일):
- A/B 누르면 해당 사이드 excerpt를 0점에서 재시작
- 전환 시 전부 음소거 후 한 사이드만 활성 — 크로스페이드 없음
- 재생 중 P/N으로 트라이얼 이동 (미투표 이동 허용, 재개 지원)

**투표**: choice(A/B/tie) + confidence(1/2/3) + 한 줄 note 입력 후 확정.
확정 즉시 `votes.tsv`에 append(한 번만, 이후 변경 불가).
12개 완료 시 `closed` 마커 파일 생성 → 스코어링 가능 상태.

**재개**: 로드 시 `votes.tsv`가 있으면 기존 투표 복원(삭제/수정 없이),
`closed` 존재 시 읽기 전용.

**UI**: presentation 모드에 `live.text` 버튼(A/B/이전/다음/투표/동률),
confidence 선택, note 필드, 진행 표시. 키보드는 `key` 오브젝트 +
동일 동작 버튼 병행(포커스 이슈 대비). 익명 trial ID만 표시 —
파일명·라벨 비노출.

**파일 IO**: `blind_ab.js`의 Max `File`로 `trials.tsv`/`votes.tsv`를 읽고,
`votes.tsv` append 및 `closed` 마커를 기록한다. 독립 Max 9.1.5에서 실제
세션 읽기와 `votes.tsv` append를 확인했지만, Live에 삽입한 M4L 디바이스의
샌드박스/권한 동작은 아직 별도 게이트다.

**소스 관리**: `.amxd`는 zip 바이너리라 리뷰 불가 → 개발은 `.maxpat` JSON
텍스트로 진행, 배포 시 Live 안에서 save-as `.amxd` 한 번 수행.

## ableton_lab.py (reaper_lab.py 미러)

```
python3 quality/ableton_lab.py listening-pack <spec.json> <dest>
python3 quality/ableton_lab.py score-preferences <run_dir>
```

- `listening-pack`: spec JSON 로드 → `blind_session.BlindTrial` 리스트 구성 →
  `make_blind_session` 호출 (컨트롤러 복사는 M4L에서 불필요 — 생략하거나
  device 경로만 출력). dest는 `ableton/out/` 하위 강제.
- `score-preferences`: `blind_session.score_session` 그대로 호출 → 출력.

## 마일스톤과 검증 게이트

| # | 작업 | 검증 |
|---|---|---|
| 1 | `ableton_lab.py` 팩 빌더 | 구현 완료: 전용 테스트 3개 및 기존 블라인드/REAPER 테스트 통과; REAPER `listen.lua` 제외 |
| 2 | maxpat 골격: 로드/재생/A-B | 정적 구현 및 Max 9.1.5 독립 스모크 완료; Live/M4L 삽입 후 오디오·청감 확인 대기 |
| 3 | 투표 기록 + closed 마커 | 12 투표 후 `score_session`이 reaper 팩과 동일 파싱·스코어 |
| 4 | 재개 + 변조 감지 | 중간 종료→재오픈 투표 유지; 오디오/votes 변조 시 score reject |
| 5 | 프로토콜 문서 + 운영 가이드 | LISTENING_PROTOCOL.md 적응본 완료 |

각 게이트는 기존과 동일하게 "측정으로만 통과" — 소리 확인은 #2에서 수동 1회,
나머지는 파일/스코어 수준 검증.

## 리스크

1. **M4L 파일 쓰기** — 절대경로 append/write가 macOS Live 샌드박스에서
   허용되는지 실기 확인 필요 (#1에서 최우선 검증; 불가 시 Max `text`의
   저장 다이얼로그 경유 또는 votes를 클립보드/파일로 한 번에 덤프하는
   폴백 설계)
2. **키 포커스** — `key` 오브젝트는 디바이스가 선택된 때만 동작 →
   모든 키 동작에 버튼 병행 (이미 설계 반영)
3. **블라인드 강도** — Live는 트랙/파일명이 보이는 환경이라 REAPER 격리
   프로파일보다 누설 가능성이 큼 → 디바이스가 session.json을 내부에서만
   읽고 UI에 trial ID 외 표시하지 않는 것으로 보완. 오퍼레이터/청감자
   분리 규칙은 프로토콜 그대로 유지
4. **오디오 품질** — `groove~` 재생은 샘플레이트 변환 시 리샘플링 품질
   이슈 가능 → 팩 스템과 Live 세션 레이트를 일치시키는 운영 규칙 명시
   (프로토콜도 동일 레이트 요구)

## 범위 외 (포팅하지 않음)

- JSFX 프로토타입 레인 — REAPER 전용. Live에서의 후보는 빌드된 실제
  플러그인으로 대체 가능(오히려 대표성↑)
- 격리 프로파일/`reaper.ini` — 해당 개념 없음. "빈 Set + 모니터링 고정"
  운영 규칙으로 대체
- AU/VST3 설치 — 게이트는 WAV 스템 재생이므로 플러그인 설치와 무관

## 다음 단계

1. `YinYengBlindAB.maxpat`와 `js/blind_ab.js`를 Live 안에서 M4L `.amxd`로 저장
2. 실제 12-trial 팩을 로드하고 `polybuffer~`/`groove~` A/B 재생·샘플레이트를 Live에서 확인
3. Live/M4L에서 투표 append·`closed` 마커·재개를 확인한 뒤 `score-preferences`로 스코어링
4. 필요하면 message 컨트롤을 `live.text`/`textedit` UI로 교체하고 수동 청감 게이트 수행
