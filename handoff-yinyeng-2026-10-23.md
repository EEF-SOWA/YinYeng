# YinYeng handoff — 2026-10-23

## 이번 세션에서 한 일

**리뷰 → 수정 → 병합 → 설치**까지 완료. `main`이 `8726301`이고,
설치된 VST3/AU는 이 머지 커밋에서 나온 바이너리다.

### 수정한 4건 (각각 회귀 테스트 포함)
1. Flux 저역이 품질 단계마다 6 dB씩 달라지던 문제 → `kFluxDrive` 0.0625, `1/fs` 계수 제거
2. 열 드리프트가 내부 레이트 배수만큼 빨라지던 문제 → 주기를 초 단위로, `evaluateDrift(index, sampleRate)`
3. `link`가 유저 프리셋·팩토리 프리셋에 반영되지 않던 문제 → 저장/복원 목록에 추가, 팩토리는 link 해제
4. 유저 프리셋을 불러오면 콤보박스가 이전 팩토리로 되돌아가던 문제 → `userPresetSentinel`

### 검증 결과
- `ctest` 11/11 PASS
- AQG `core` PASSED ([리포트](docs/validation/2026-10-23-review-fixes/aqg/report.md))
- 품질 순서 48 kHz: Eco −71.4 / Normal −74.2 / High −78.3 dB
- 품질 순서 96 kHz: Eco −56.0 / Normal −56.3 / High −57.9 dB (STATUS의 open 항목 종료)
- 저역 H3/H1 정렬: Eco −13.00 / Normal −12.98 / High −13.01 dB
- **AU validation: SUCCEEDED** (`auval -v aufx Yy01 Eons`)

### 설치 상태
- `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` — sha256 `0d58d1a1…64106c85`
- `~/Library/Audio/Plug-Ins/Components/YinYeng.component` — sha256 `be2211a0…33dd8ce`
- provenance: `../tools/deployed.jsonl` 마지막 YinYeng 항목 = commit `8726301`, dirty 0
- 서명: ad-hoc(개발 서명). 배포용 Developer ID 서명·공증은 미완.
- 검증: `codesign --verify --deep --strict` 통과(Rebuild 후 재서명 필요했음 — 아래 참고)

## 원복(롤백) 방법

```sh
# 1) 이전 바이너리로 되돌리기 (설치 직전 백업)
B=~/Library/Audio/Plug-Ins/.yinyeng-prefix-backup-20261023
rm -rf ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3 ~/Library/Audio/Plug-Ins/Components/YinYeng.component
cp -R "$B/YinYeng.vst3" ~/Library/Audio/Plug-Ins/VST3/
cp -R "$B/YinYeng.component" ~/Library/Audio/Plug-Ins/Components/
codesign --force --deep --sign - ~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3
codesign --force --deep --sign - ~/Library/Audio/Plug-Ins/Components/YinYeng.component
```

`deploy.sh`가 자동으로 만든 백업도 남아 있다:
`VST3/.YinYeng.vst3.bak-20261023-020434`, `Components/.YinYeng.component.bak-20261023-020434`.

## 삭제한 것 (복구는 rebuild)

`build`, `build-8014-verify`, `build-plugin`, `build-qcheck`, `build-uad-ref`,
`build-verify`, `dist`, `Distribution` — 합계 약 1.9 GB. 모두 `cmake -S . -B build`로 재생성된다.

`/tmp` 쪽 리뷰용 임시물(`yinyeng-review`, `yinyeng-install`, `yy-*` 등)도 정리했다.

## 주의사항 (다음 사람이 꼭 알아야 할 것)

1. **체크아웃 경로에 `&`가 있다.** `Yin&Yeng` 폴더에서는 VST3 매니페스트 단계가 깨진다.
   반드시 `ln -s "$PWD" /tmp/yinyeng-src && cmake -S /tmp/yinyeng-src -B /tmp/build`로 빌드할 것.
2. **빌드 직후 바이너리는 서명 검증을 통과하지 못한다.** VST3 매니페스트가 서명 후에 생성되어
   봉인이 깨지고, AU는 서명 자체가 없다. 설치 후 반드시 아래를 실행:
   ```sh
   codesign --force --deep --sign - <bundle>
   codesign --verify --deep --strict <bundle>
   ```
   서명하면 해시가 바뀌므로 provenance 기록은 서명 **후에** 다시 찍어야 한다.
3. **`YinYengQualityRender`는 모르는 `--name` 인자를 이제 거부한다.** 이번 세션에서 조용히
   무시되던 버그를 고쳤다. 예전 스크립트가 미지원 플래그를 넘기면 이제 에러로 멈춘다.

## 남은 게이트

- **청취 확인**: Eco/High의 flux가 Normal 쪽으로 이동했다. 저역 위주 소재(킥·베이스·버스)에서
  직접 들어보고 판단해야 한다.
- pluginval, Ableton 실제 로드 확인(설치는 됐고 auval은 통과했지만 Ableton 스캔 결과는 미확인).
- Developer ID 서명 + notarization, pkg 배포.

## 정리 후보 (미실행, 필요 시 판단)

git이 추적하지 않는 렌더 자산 약 584 MB가 남아 있다:
- `docs/sound-quality-review/*.zip` 3개 × 51 MB
- `docs/sound-quality-review/*/real-listening/`
- `docs/ui-concepts/` 243 MB

모두 `.gitignore` 대상이라 리포에는 안 들어가지만 디스크는 차지한다. 재생성 가능 여부는
`quality/` 스크립트로 확인 후 삭제 권장.

## 정리 라운드 (같은 날 오후, "정리하자" 요청)

빌드 산출물에 이어 **재생성 가능한 렌더 자산의 중복**을 제거했다. zip과 디렉터리가
같은 내용을 두 벌 갖고 있던 것만 손댔고, 원본이 하나뿐인 자료는 그대로 뒀다.

| 제거 | 근거 | 절감 |
|---|---|---|
| `docs/sound-quality-review/*/real-listening/` 3개 | 각 디렉터리의 zip이 동일 파일을 그대로 포함(`unzip -l` 비교로 확인) | 184 MB |
| `docs/ui-concepts/2026-09-03/` + `yinyeng-ui-concepts-2026-09-03.zip` | 두 zip 합집합이 디렉터리 전체(55개)를 덮음. 50.zip이 완전 포함 | 133 MB |
| `docs/ui-concepts/__pycache__/` | 빌드 잔여물 | — |
| `docs/sound-quality-review/**/*.reapeaks` | REAPER 캐시 | — |

`docs/*`는 641 MB → 297 MB. 리포 전체 858 MB → 540 MB.

### 남긴 것과 이유
- **`docs/sound-quality-review/*.zip` 3개 (각 51 MB)**: 이제 이 zip들이 `real-listening/`의
  유일한 원본이다. `REPORT.md`가 `real-listening/`을 증거로 인용하므로 삭제하면 근거가 사라진다.
  필요하면 `unzip`으로 복원 가능.
- **`docs/ui-concepts/yinyeng-ui-concepts-50-2026-09-03.zip` 95 MB**: 2026-09-03 콘셉트 55장의
  유일한 원본.
- **`docs/ui-concepts/yinyeng-ui-concepts-2026-10-17.zip` 5.2 MB**: `2026-10-17/` 디렉터리와
  중복이지만 5 MB라 무시. 원하면 삭제해도 무방.
- **`docs/ui-skins/yinyeng-ui-skins-2026-09-06.zip` 3.5 MB**: 현재 TRIGRAM 스킨 렌더 원본.

### 추가 정리 후보 (미실행)
`docs/ui-concepts/`에 2026-09-03 시절 콘셉트(50장)가 zip으로만 남아 있고, 현재 제품 스킨은
JADE/CELADON/VERMILION/MOONLIGHT/TRIGRAM 5종이다. 옛 콘셉트가 필요 없다면 95 MB zip을 지워도
빌드·테스트에는 영향이 없다.
