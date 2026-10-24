# Ableton Live 12.4.5 호스트 게이트

- 작성: 2026-10-25
- 대상 트리: `feat/ui-hardware-polish` @ `3519308`, Release universal(`arm64;x86_64`), Ninja, eon-platform `v0.1.6-yinyeng2`
- 측정 머신: Apple M1 Ultra, macOS 15.7.9
- 호스트: Ableton Live 12 Suite 12.4.5 (build `2026-08-19_225ce5e356`), PID 43370 (2026-10-24 10:32:26 시작, 이번 회차 동안 재시작 없음)
- 이번 회차는 `Source/**`를 수정하지 않았다. 이 커밋은 `docs/validation/2026-10-24-ableton-host/`만 담는다.
- REAPER는 범위 밖이며 사용하지 않았다.

이번 회차의 목적은 "플러그인이 Ableton에서 실제로 로드되고, 소리를 처리하며, 저장·재로드 후에도 상태를 유지하는가"를 확인하는 것이다. 음질 판정과 배포 서명은 별도 게이트다.

## 1. 결론

1. **빌드·자동 검사·pluginval은 통과했다.** Release universal 빌드가 생성됐고(arm64·x86_64), CTest 12/12, pluginval VST3·AU strictness 10(Editor 테스트 포함)이 SUCCESS다.
2. **Live가 canonical VST3 번들을 스캔해 플러그인 DB에 등록했고, Set은 VST3 2개와 AUv2 1개 인스턴스를 복원했다.** 앱 로그에 `EEF LABs 'YinYeng' v0.1.0 (cid: {56535459-7930-3179-696E-79656E670000})` 로드가 남는다.
3. **20초 클립이 실제로 재생됐다.** transport `Play=1`과 클립 상태 `playing`을 확인했고, 재생 중 화면을 캡처했다. CPU 미터 6%는 별도 시점에 관측했다.
4. **High(16x)가 기본값이고 Set에도 저장됐다.** 저장된 플러그인 상태 두 곳에 `<PARAM id="quality" value="2.0"/>`가 있다. 소스 기본값도 `{ "Eco", "Normal", "High" }`의 인덱스 2다.
5. **Save As → 재로드에서 플러그인 상태가 복원됐다.** 첫 재로드는 Settings에서 AUv2가 꺼져 있어 AUv2 인스턴스 하나가 실패했고, Settings를 원래대로 되돌리고 rescan한 뒤의 두 번째 재로드는 오류 없이 상태·High·재생까지 확인됐다.
6. **CPU 6%는 Live 표시값이며 인스턴스 단위 비용이 아니다.** 중립 매크로(yin=0, yang=0)에서 얻은 짧은 스팟 관측이고, Set에는 VST3 2개와 AUv2 1개가 함께 들어 있다.
7. **아직 "상용 출시 준비 완료"가 아니다.** 실제 청취, Developer ID 서명·공증, 공식 Steinberg VST3 SDK validator, 장시간·다중 인스턴스 스트레스가 남아 있다.

## 2. 게이트

| 게이트 | 방법 | 결과 |
|---|---|---|
| Release 빌드 | `cmake` + Ninja, `CMAKE_OSX_ARCHITECTURES=arm64;x86_64` | PASS, `lipo -archs` = `x86_64 arm64` |
| CTest | `ctest --output-on-failure` | 12/12 PASS (23:12–23:13, 테스트 시간 합 19.03 s) |
| pluginval VST3 | strictness 10, `/private/tmp/t10-canon/YinYeng.vst3` | SUCCESS |
| pluginval AU | strictness 10, 빌드 산출 AU | SUCCESS |
| Live 플러그인 스캔 | Live 플러그인 DB 확인 | 설치본·canonical 두 VST3 모듈 등록(`scanstate=1`) |
| Live 로드 | Set 열기 + 앱 로그 | PASS, VST3 2 + AUv2 1 인스턴스 |
| 실제 재생 | 클립 launch, AX·캡처 | PASS, `playing`, 재생 중 캡처 |
| CPU | Live Performance Impact Meter | 6% 표시(중립 매크로, 스팟) |
| Save As | Set 저장 | PASS |
| 재로드 | 같은 앱에서 Set 다시 열기 | 첫 회 AUv2 실패 → Settings 원복·rescan 후 정상 |
| 청취 | — | **미수행** |

`ctest` 12개: `YinYengQualityFixtureTests`, `YinYengQualityOrdering`, `YinYengQualityOrdering96k`, `YinYengDSPTests`, `YinYengLevelMatcherTests`, `YinYengFactoryPresetTests`, `YinYengPresetRenderTests`, `YinYengEonCoreTests`, `YinYengPluginTests`, `YinYengEditorContractTests`, `YinYengUIShot`, `YinYengVST3Manifest`.

## 3. 바이너리 식별

| 역할 | 경로 | SHA256 | mtime |
|---|---|---|---|
| 이번 빌드 VST3 | `/tmp/yinyeng-repro-check/YinYeng_artefacts/Release/VST3/...` | `0e809ebd…4c54` | 2026-10-24 23:12:26 |
| canonical VST3(Live 대상) | `/private/tmp/t10-canon/YinYeng.vst3` | `0e809ebd…4c54` | 2026-10-24 23:12:26 |
| 이번 빌드 AU | `/tmp/yinyeng-repro-check/YinYeng_artefacts/Release/AU/YinYeng.component` | `d3c611d2…58cc` | 2026-10-24 23:12 |
| 설치 VST3 | `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` | `ed427014…2511` | 2026-10-23 22:10:36 |
| 설치 AU | `~/Library/Audio/Plug-Ins/Components/YinYeng.component` | `17c25fc5…80bb` | 2026-10-24 09:33:13 |

canonical VST3와 이번 빌드 VST3의 바이너리 SHA256이 같다. 즉 canonical은 새 빌드의 복사본이고, 설치본과는 다른 바이너리다. **이번 Ableton 증거는 "새 빌드를 시스템에 설치했다"는 뜻이 아니다.** Live가 custom 폴더(`/private/tmp/t10-canon`)를 스캔해 별도 모듈로 등록한 것이다.

Live 플러그인 DB(`Live-plugins-1.db`)에는 같은 CID의 모듈 두 개가 있다.

| module_id | path | fingerprint |
|---:|---|---|
| 709 | `/Users/sungha/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` | `98bdd0:6adb5ccc` |
| 854 | `/private/tmp/t10-canon/YinYeng.vst3` | `98bdc0:6adcbcca` |

`auval`은 설치 AU만 검사하므로 이번 canonical AU의 증거로 인용하지 않는다.

## 4. 호스트 환경

| 항목 | 값 |
|---|---|
| 출력 장치 | Mac Studio Speakers (0 In, 2 Out) |
| 샘플레이트 / 버퍼 | 48 000 Hz / 512 samples |
| 입출력 레이턴시 | 0.00 ms / 13.8 ms |
| 템포 / 박자 | 96 BPM / 4/4 |
| 전역 퀀타이즈 | 1 Bar |
| 테스트 클립 | 20 s, 48 kHz, 16-bit, stereo, SHA256 `580cb7c7…b528` |

1 Bar 퀀타이즈 때문에 클립을 launch해도 즉시 `playing`이 되지 않는다. 이번 측정에서도 launch 후 약 2.5–3.4 s 뒤에야 `playing`이 관측됐다.

## 5. 로드와 실제 재생

Set의 트랙 구성은 다음과 같다.

| 트랙 | 장치 |
|---|---|
| 3-Audio | AUv2 YinYeng |
| 4-Audio | VST3 YinYeng |
| 5-test-20s-48k | VST3 YinYeng + 20초 클립(측정 대상) |

측정 대상 트랙은 5번이고, 클립과 플러그인이 같은 트랙에 있다. 따라서 재생 중 플러그인은 실제 클립 신호를 처리한다.

앱 로그의 로드 흔적:

```text
23:16:12  Audio Unit v2: Created: YinYeng
23:20:25  VST3: Going to create: YinYeng
23:20:25  VST3: plugin processor successfully loaded: EEF LABs 'YinYeng' v0.1.0 (cid: {56535459-7930-3179-696E-79656E670000})
23:20:25  VST3: parameter count is 11
23:20:25  VST3: Created: YinYeng
```

재생 확인은 AX 트리에서 `Transport.Play Value: 1`, 클립 상태 `test-20s-48k, playing`, `Device Activator Value: 1`, `Quality: High`를 읽고, 같은 시점 화면을 캡처해 남겼다. 캡처에는 트랜스포트가 진행 중이고(5.3.4), 클립 파형 위 재생 헤드가 이동 중이며, 장치 패널의 Quality가 High, Yin/Yang이 0.000, Mix 1.000인 상태가 보인다.

`evidence/ableton-20s-playing.png` (1081×881, SHA256 `c2cc1606…877d`)

`evidence/canonical-high-ui.png`는 플러그인 에디터를 단독 캡처한 것이다(980×650, SHA256 `639bc405…dad9`). 창 제목이 `YinYeng/5-Audio`로, 당시 5번 트랙 이름이 `5-Audio`였음을 보여준다. 이후 트랙 이름이 `5-test-20s-48k`로 바뀌었고, 저장된 Set에는 바뀐 이름이 들어 있다.

**바이너리 출처의 한계.** Live 프로세스 메모리에는 설치 VST3, 설치 AU, canonical VST3 세 바이너리가 모두 매핑돼 있다. Set은 같은 CID만 저장하므로(`device:vst3:audiofx:56535459-…`), 두 VST3 인스턴스가 각각 어느 번들인지, 혹은 둘 다 같은 번들인지 로그와 Set만으로는 증명할 수 없다. 아래 CPU 수치는 "Set 전체의 Live 표시값"이지 "canonical 16x 인스턴스의 비용"이 아니다.

## 6. CPU

원자료는 `evidence/ableton-cpu-timeseries.json`이다. 값은 Live의 Performance Impact Meter(AX `Transport.CpuUsage`)를 읽은 표시값이며, OS 전체 CPU나 인스턴스별 비용이 아니다.

| 구간 | 관측 | 값 |
|---|---|---|
| 재생 중(중반) | 6회 연속 | 6% |
| 정지 직후 | 4회 | 4%, 4%, 4%, 5% |
| 재생 재개 전 대기 | 2회 | 4%, 4% (`triggered`) |
| 재생 중(재개 후 19.1 s) | 10회 | 6% |

재생 중 16회는 모두 6%, 재생 전·정지 직후 6회는 4%(마지막 1회 5%)였다. 표시 델타는 2 포인트다. 재생을 다시 시작하는 동안 arrangement 위치가 94.2 → 101.3 bar로 진행해 트랜스포트가 실제로 돌고 있었음을 확인했다.

해석에 필요한 배경: canonical 빌드의 자체 측정(`docs/validation/2026-10-24-high-16x-alias/REPORT.md` §6)에서 High 16x는 48 kHz·20초 렌더 기준 중립 매크로 3.3%, hot 매크로 38–39%(1코어)다. 이번 Set은 중립 매크로이므로 6% 표시는 규모가 맞지만, 미터가 어느 단위로 정규화되는지와 스무딩 때문에 정확한 대응 관계는 주장하지 않는다.

Overload 지시등은 AX에 버튼으로 존재하지만 상태 값을 노출하지 않아, 이 데이터로 "울리지 않았다"를 판정하지 않는다.

## 7. 저장과 재로드

저장된 Set은 `/tmp/t10-ableton/yinyeng-ableton-validation-20261024 Project/yinyeng-ableton-validation-20261024.als`(39 518 bytes, 2026-10-24 23:44:32, SHA256 `683cff58…82db`)다. 해제한 XML은 `/tmp/t10-ableton/set.xml`(732 561 bytes, SHA256 `cae8bd49…89ed`)이다.

플러그인 상태는 hex로 인코딩된 16진 버퍼 안에 있다. 디코드하면 두 VST3 인스턴스 모두 다음 파라미터를 담고 있다.

```xml
<PARAMETERS selectedFactoryPreset="0">
  <PARAM id="analogFinish" value="0.0"/>
  <PARAM id="autoGain" value="1.0"/>
  <PARAM id="bypass" value="0.0"/>
  <PARAM id="input" value="-5.364418029785156e-7"/>
  <PARAM id="link" value="0.0"/>
  <PARAM id="mix" value="1.0"/>
  <PARAM id="output" value="-5.364418029785156e-7"/>
  <PARAM id="quality" value="2.0"/>
  <PARAM id="yang" value="0.0"/>
  <PARAM id="yin" value="0.0"/>
  <PRESETS/>
</PARAMETERS>
```

Live의 `PluginEnumParameter Id="11"`(`ParameterName "Quality"`)는 `Manual Value="1"`, `LastItemCount=3`이다. Live는 enum을 0–1로 정규화하므로 1.0은 마지막 항목이고, 플러그인의 항목 순서(Eco, Normal, High)상 High다. UI 표시(`High`)와 내부 `quality=2.0`이 일치한다.

### 7.1 첫 재로드 — AUv2 실패

23:51:03에 같은 앱에서 Set을 다시 열었을 때, Settings에서 AUv2가 꺼져 있어 AUv2 인스턴스 복원이 실패했다.

```text
23:51:03.665230  Audio Unit v2: Going to restore: YinYeng
23:51:03.665561  error: Audio Unit v2: Restore 1 failed: YinYeng
23:51:03.668750  VST3: plugin processor successfully loaded: ... (cid: {56535459-…})
```

VST3 두 인스턴스는 정상 복원됐고, 누락 플러그인 다이얼로그가 떴다. 이것은 플러그인 결함이 아니라 호스트 설정 상태 때문이다.

### 7.2 Settings 원복과 두 번째 재로드

Settings를 다음 값으로 되돌리고 rescan했다(23:51:51, 23:52:15 스캐너 실행).

- AUv2 On, AUv3 On
- VST2 System On, VST2 Custom Off
- VST3 System On, VST3 Custom On(`/private/tmp/t10-canon`)
- Multiple Plug-In Windows On, Auto-Hide Off, Auto-Open On

23:52:57에 다시 열었을 때 누락 플러그인 다이얼로그가 없었고, 로그에 AUv2 복원 성공이 남았다.

```text
23:52:57.269701  Audio Unit v2: Going to restore: YinYeng
23:52:57.275471  VST3: plugin processor successfully loaded: ... (cid: {56535459-…})
23:52:57.615090  Audio Unit v2: Restored: YinYeng
```

이후 AX에서 `Play=0`, `Device Activator Value: 1`, `Quality: High`를 확인했다. 클립을 다시 재생해 `playing`을 확인하고 재생 중 화면을 캡처했으며, CPU 6%는 별도 시점에 관측했다.

`evidence/ableton-reload-playing.png` (969×769, SHA256 `c32bab27…1210`, 2026-10-24T23:57:34+09:00)

**부수 관찰.** 재로드 후 클립 뷰의 Warp BPM 표시가 96.00에서 120.00으로 달라졌다. 플러그인 상태가 아니라 Ableton 클립 설정이고, 이번 회차에서 원인을 추적하지 않았다. 재생 자체와 플러그인 파라미터 복원에는 영향이 없었다.

## 8. 미수행과 한계

- **실제 청취·블라인드 청취를 하지 않았다.** 따라서 음질·음색·아티팩트에 대한 판정은 이 보고서 범위 밖이다.
- **Developer ID 서명·공증을 하지 않았다.** 배포 가능성은 별도 게이트다.
- **공식 Steinberg VST3 SDK validator를 돌리지 않았다.** pluginval 로그에도 `Skipping vst3 validator as validator path hasn't been set`이 남아 있다. AU 쪽 `auval`은 `exited with code: 0`이며 설치 AU를 검사한 것이다.
- **장시간·다중 인스턴스 스트레스와 드롭아웃 측정을 하지 않았다.** 20초 클립 1회 재생이 전부다.
- **설치본을 새 빌드로 갱신하지 않았다.** Live가 custom 폴더의 canonical 번들을 스캔한 것이지, 시스템 설치를 검증한 것이 아니다.
- **인스턴스별 바이너리 출처를 증명하지 못했다**(§5).
- CPU는 Live 표시값이며 스무딩이 있다. 정지 직후에도 4–5%가 남았다.

## 9. 재현 명령

```bash
ln -sfn "<repo>" /tmp/yinyeng-repro-src
cmake -S /tmp/yinyeng-repro-src -B /tmp/yinyeng-repro-check -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build /tmp/yinyeng-repro-check
ctest --test-dir /tmp/yinyeng-repro-check --output-on-failure
```

pluginval은 앱에서 strictness 10과 대상 번들 경로를 지정해 실행했다. 로그 헤더에 strictness와 스캔 경로가 남아 있고, CLI 인자는 보존되지 않았다.

CTest 원문, Set, 앱 로그, WAV는 `/tmp`와 `~/Library`에 있으며 저장소에 넣지 않았다. 저장소에는 캡처 3장과 CPU 원자료만 둔다.

## 10. 증거 파일

| 파일 | SHA256 |
|---|---|
| `evidence/ableton-20s-playing.png` | `c2cc1606820f75867bce357f5f4d4a6556aedd065dc82fb60f20eb595ee5877d` |
| `evidence/ableton-reload-playing.png` | `c32bab27d3ea46b64216d8bb553fd28a682a231660a0718eeaf650d280901210` |
| `evidence/canonical-high-ui.png` | `639bc40574bf61f9801cc3bffb410b5195c58d2f8a31312f262f0488d3bbdad9` |
| `evidence/ableton-cpu-timeseries.json` | 아래 `SHA256SUMS.txt` 참조 |
