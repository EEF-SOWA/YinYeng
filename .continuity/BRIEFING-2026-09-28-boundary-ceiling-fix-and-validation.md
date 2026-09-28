# BRIEFING — 2026-09-28 — 플러그인 경계 ceiling 수정 + 후보 검증 완료

세션 목표: 리뷰에서 발견된 경계 ceiling 이중 적용을 수정하고, 후보를 재빌드·
재측정·재검증해 GitHub에 발행. 전부 완료.

## 리모트 / 커밋 상태

- 리포: `https://github.com/seeeungha/YinYeng` (private). 원래
  `eefsowa-source/YinYeng` remote는 404 — `seeeungha` 계정 아래에 새로
  만들고 `origin` 재지정. gh 계정이 `eefsowa-source`/`seeeungha` 두 개
  등록돼 있고 active가 자주 `eefsowa-source`로 바뀌어 push가 404로
  실패한다. 실패 시 `gh auth switch -u seeeungha` 후 재시도.
- 최신 커밋: `37b7b82 docs: record pluginval pass and auval environment
  limitation`. 작업트리 클린, remote 동기화됨.
- 주요 커밋: `1073fd3`(경계 fix + dry 경로), `fd65df9`(ignore),
  `2fbc407`(재측정 증거), `e01fd9a`(ableton/.continuity 트래킹)

## 채택된 변경 (커밋 1073fd3)

- `Source/DSP/YinYengDSP.cpp`: `kBoundaryKneeTop=0.961`,
  `kBoundaryRange=0.019` 추가(asymptote 정확히 0.98) 후
  `applyOutputCeiling()`이 wet 컬러 knee 대신 이 전용 곡선 사용.
  `YinYengDSP.h` 주석도 실제 동작에 맞게 갱신.
- `Tests/PluginTests.cpp`: `foldedAliasRatio()`에 f≤0 / f≥Nyquist 가드
  (무한루프 방지), 경계 테스트 floor 0.90→0.95(구 동작 0.9486을 잡아냄),
  `testPluginBoundaryCeilingPassesHotDry` 신규, 세 품질 경로 모두 커버.

## 측정 결과 (플러그인 경로, 수정 후)

375Hz / 0.8 amp / Yin=Yang=0.5 / Input=+24dB / Quality=Normal:

| Mix | peak | THD |
| ---: | ---: | ---: |
| 0.00 | 0.7996413 | −152.447 dB |
| 0.25 | 0.8446906 | −16.726 dB |
| 0.50 | 0.8897397 | −11.706 dB |
| 0.75 | 0.9347888 | −9.110 dB |
| 1.00 | 0.9799424 | −7.485 dB |

Mix=1 peak이 0.9486 → 0.9799로 wet 0.98 asymptote가 경계를 통과해 유지되고,
재구성 overshoot는 여전히 ≤0.98로 바운드된다. REPORT.md 섹션 F에 증거 기록
(`YinYengDSP.cpp` SHA-256 포함).

## 검증 게이트 상태

- 후보 빌드 `/private/tmp/yinyeng-ceilfix`(`&` 없는 경로): CTest **11/11** —
  `YinYengVST3Manifest` 포함. in-repo `build-plugin/`의 manifest 실패는
  경로의 `&` 문자 때문이며 환경 이슈로 확정.
- `pluginval` strictness 5 VST3: **SUCCESS**.
- 새 후보 바이너리 설치됨: `~/Library/Audio/Plug-Ins/Components/YinYeng
  .component` + `.../VST3/YinYeng.vst3`(9/23 수정 전 빌드 교체).

## 환경 주의사항 (재발 방지)

- **`auval` 미동작**: 에이전트 셸에서 AudioComponentRegistrar가 Apple 내장
  63개만 반환하고 서드파티 AU(상용 notarized 포함) 전부 미등록 — YinYeng
  문제 아님. 사용자 터미널에서 `auval -v aufx Yy01 Eons` 필요.
- **THD 윈도는 정수 사이클**: 375Hz@48k는 128샘플/사이클. 24000샘플
  (187.5사이클) 윈도로 분석하면 누설로 −58.7dB 같은 가짜 THD가 나온다.
  24576샘플(192사이클) 사용.
- **`YinYengQualityRender` 인자는 `--name value` 쌍** 필수.
- 컴포넌트 재설치 후 registrar 캐시: `rm -rf ~/Library/Caches/AudioUnitCache
  ~/Library/Caches/com.apple.audiounits.sandboxed.cache ~/Library/Caches/
  audiocompregistry` + `killall -9 AudioComponentRegistrar` — 본 세션에서는
  해결 못했으니 사용자 세션에서 확인.

## 남은 게이트 (사용자 참여 필요)

1. `auval -v aufx Yy01 Eons` — 사용자 터미널.
2. Ableton 실기 청감 — `ableton/` M4L 블라인드 A/B, 12-trial 투표.
   `PLAN.md` 기준으로 파일 권한·리콜·장시간 CPU도 미검증.
3. 서명·공증 — Developer ID 필요, 배포 시점.
4. `git status` 미추적 0개 — 다음 세션은 클린 상태에서 시작.
