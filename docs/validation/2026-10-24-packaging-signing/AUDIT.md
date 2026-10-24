# macOS 코드 서명·공증·.pkg/.dmg 배포 준비 감사

- 작성: 2026-10-24
- 대상 트리: `feat/ui-hardware-polish` @ `3f7a9613209888143a56c0d48ff3b355e8130eae` + 미커밋 WIP (dirty worktree)
- 검사 머신: macOS 15.7.9 (24G830), arm64, Xcode 16.2 (16C5032a)
- 범위: 읽기 전용. 서명·공증·설치·스크립트 수정은 하지 않았다. 이 문서는 배포 준비 상태의 감사이며, **서명이나 공증이 실제로 동작함을 증명하지 않는다.**

## 1. 결론

1. **현재 패키징은 로컬 설치용 ad-hoc `.pkg`까지만 만든다.** `pkgbuild` 산출물은 서명되지 않고, 공증·staple·`.dmg` 생성 단계가 없다.
2. **Developer ID Application / Developer ID Installer 인증서가 이 머신에 없다.** codesigning identity는 Apple Development 하나뿐이다.
3. **공증 자격 증명은 확인할 수 없다.** 저장소에 `--keychain-profile` 이름이 문서화되어 있지 않아 `notarytool history`를 실행하지 않았다.
4. **설치본 VST3/AU는 ad-hoc 서명이고 hardened runtime·secure timestamp가 없다.** `spctl`의 "accepted"는 이 머신의 Gatekeeper assessment가 꺼져 있어 근거가 되지 않는다.
5. **현재 빌드 산출물과 `dist/` 패키지가 없다.** 감사한 바이너리는 설치본 두 개뿐이며 SHA256은 §4에 있다.
6. **CI는 빌드·테스트·pluginval·auval·아티팩트 업로드만 한다.** 서명·패키징·공증 단계와 관련 시크릿이 없다.

## 2. 현재 패키징이 하는 일

`scripts/package_macos.sh` (2026-09-30 커밋 `44fc26c` 이후, 현재 WIP에서 bundle/package id 변경) 동작:

| 단계 | 실제 동작 | 배포 가능 패키지에 필요한가 |
|---|---|---|
| 빌드 | `cmake` Release, `YINYENG_BUILD_PLUGIN=ON`, `YINYENG_ENABLE_WDF=ON`, 타깃 `YinYeng_VST3`/`YinYeng_AU`. 경로의 `&` 때문에 `${TMPDIR}/yinyeng-package-source` 심링크로 configure | 충족 |
| 산출물 검사 | 번들 존재, `CFBundleExecutable` 실행 권한, `CFBundleIdentifier == com.eeflabs.yinyeng`, `lipo -archs` 출력 | 부분 충족 (아키텍처 값은 출력만 하고 판정하지 않음) |
| 스테이징 | `mktemp -d` 아래 `Library/Audio/Plug-Ins/VST3`, `.../Components`에 `ditto` | 충족 |
| 서명 | 기본 `adhoc`: `codesign --force --deep --sign -`. `--sign developer-id`: keychain에 identity가 있는지 확인 후 `codesign --force --deep --options runtime --timestamp --sign <id>` | Developer ID Application 경로는 있으나 **인증서가 없어 실행 불가**. `--deep`은 deprecated |
| 검증 | `codesign --verify --deep --strict --verbose=2` | 충족 (ad-hoc 검증만) |
| 패키지 | `pkgbuild --root <staging> --identifier com.eeflabs.yinyeng.plugins --version 0.1.0 --install-location /` → flat component pkg | **pkg 자체 서명 없음** |
| 체크섬 | `shasum -a 256 <pkg>` sidecar | 충족 |
| 링크 | `~/.local/bin/YinYeng.pkg`, `YinYeng-latest.pkg` 심링크 | 로컬 편의용 |
| 공증 | 없음 | **없음** |
| staple | 없음 | **없음** |
| .dmg | 없음 | **없음** |
| entitlements | 파일 없음, 서명 시 `--entitlements` 없음 | 현재 번들에 중첩 코드가 없어 필수는 아니지만, 배포 정책으로 명시해야 함 |
| CI | `.github/workflows/ci.yml` → `eefsowa-source/eon-ci`의 reusable workflow 호출 | **서명·패키징·공증 없음** |

추가 사실:

- 스크립트 헤더 주석은 "2026-09-24 package ... identifier `com.eonaudio.yinyeng.plugins`"라고 적혀 있지만, 현재 WIP 코드는 `com.eeflabs.yinyeng` / `com.eeflabs.yinyeng.plugins`를 쓴다. 설치본의 bundle id도 `com.eeflabs.yinyeng`이다. 주석이 오래되었거나 패키지 identity가 WIP에서 바뀐 상태다.
- 이전 `dist/YinYeng-0.1.0-universal-20260930.pkg`는 현재 없다. `dist/` 디렉터리 자체가 없고 `~/.local/bin/YinYeng.pkg`는 dangling symlink다. sidecar에 기록된 SHA256 `1ce6a86bd279efb620d8a4456807e55ce97cf037157259de968474fc89bc77ac`은 **파일이 없어 검증할 수 없다.**
- `pkgbuild --install-location /`로 payload를 만들므로 `/Library/Audio/Plug-Ins/...`에 시스템 전역 설치된다. 설치에 관리자 권한이 필요하다.

CI reusable workflow(`eefsowa-source/eon-ci@0e381ce3`)가 하는 일: self-hosted `eon-mac`/Windows에서 configure·build, CTest, pluginval strictness 10, macOS에서 `auval`, 아티팩트 SHA256 기록, 14일 보관 업로드. 서명·notarization·pkg/dmg 단계는 없다. `ci.yml`의 권한은 `contents: read`이고 시크릿을 참조하지 않는다.

## 3. 로컬 capability (상태 변경 없음)

| 검사 | 명령 | 관찰 결과 |
|---|---|---|
| codesigning identity | `security find-identity -v -p codesigning` | `1 valid identities found` — `Apple Development: mbdtf7@gmail.com (Q5676A4G24)` (SHA-1 `8B47420A3B60C44F98B4C36AC7EA9343204BAE98`) |
| 전체 identity | `security find-identity -v -p basic` | 같은 Apple Development 1건. **Developer ID Application/Installer leaf 없음** |
| Developer ID 인증서 검색 | `security find-certificate -a -c 'Developer ID' -Z` | `Developer ID Certification Authority` 중간 CA 2건만 존재. leaf 인증서가 아님 |
| Xcode | `xcodebuild -version` | `Xcode 16.2`, `Build version 16C5032a` |
| notarytool | `xcrun notarytool --version` | `1.0.0 (37)` |
| notarytool history | 저장소에 프로필명이 없어 **실행하지 않음** | 자격 증명 검증 불가 |
| stapler | `xcrun --find stapler` | `/Applications/Xcode.app/Contents/Developer/usr/bin/stapler` (실제 파일 존재) |
| stapler help 반환값 | `xcrun stapler --help >/dev/null 2>&1; echo $?` | **64** (사용법 출력 후 usage error). `/usr/bin/stapler --help`도 64. 따라서 `stapler --help && echo ok` 검사는 false negative를 낸다 |
| pkg 도구 | `xcrun --find pkgbuild productsign productbuild hdiutil` | 각각 `/usr/bin/pkgbuild`, `/usr/bin/productsign`, `/usr/bin/productbuild`, `/usr/bin/hdiutil` |
| Gatekeeper | `spctl --status` | `assessments disabled` — 로컬 `spctl ... accepted`는 배포 판정 근거가 아님 |
| keychain | `security list-keychains -d user` | `login.keychain-db` 하나 |

## 4. 현재 바이너리의 서명 상태

### 4.1 빌드 산출물

`find . -maxdepth 4 -name 'YinYeng.vst3'` 결과 없음. 저장소에 `build*`/`dist/` 디렉터리가 없다. 따라서 **빌드 디렉터리의 VST3/AU는 검사할 수 없다.** 아래는 설치본 읽기 전용 검사다.

### 4.2 설치된 VST3

- 경로: `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3`
- 실행 파일: `Contents/MacOS/YinYeng` (universal `x86_64 arm64`, `LC_BUILD_VERSION minos 15.0`)
- `codesign -dv --verbose=4`: `Identifier=com.eeflabs.yinyeng`, `flags=0x2(adhoc)`, `Signature=adhoc`, `TeamIdentifier=not set`, `Sealed Resources version=2`
- `codesign -d --entitlements :-`: entitlement 없음
- `codesign --verify --deep --strict`: `valid on disk`, `satisfies its Designated Requirement`
- `spctl -a -vvv -t install`: `accepted`, `override=security disabled` (Gatekeeper가 꺼진 로컬 결과)
- binary SHA256: `ed42701479c50ab186f1d4095773d9a1bddb8eeae49b4282ff69aab635002511`

### 4.3 설치된 AU

- 경로: `~/Library/Audio/Plug-Ins/Components/YinYeng.component`
- 실행 파일: `Contents/MacOS/YinYeng` (universal `x86_64 arm64`, `LC_BUILD_VERSION minos 15.0`)
- `codesign -dv --verbose=4`: `Identifier=com.eeflabs.yinyeng`, `flags=0x2(adhoc)`, `Signature=adhoc`, `TeamIdentifier=not set`
- entitlement 없음, `codesign --verify --deep --strict` 통과
- `spctl -a -vvv -t install`: `accepted`, `override=security disabled`
- binary SHA256: `17c25fc5d2fa5a9317a58df6cc141546f137fd8bdffde53946d1856b51ba80bb`

두 바이너리 모두 `flags`에 `runtime`(0x10000)이 없고 CMS timestamp도 없다. 배포 요건(hardened runtime + secure timestamp)을 충족하지 않는다.

## 5. 배포에 빠진 것

1. **Developer ID Application 인증서** — 번들 서명 자체가 불가.
2. **Developer ID Installer 인증서** — `.pkg` 서명(`productsign`) 불가.
3. **Notary 자격 증명/프로필** — `notarytool submit` 불가. 저장소에 프로필명이 없고 로컬 검증도 하지 않았다.
4. **`.pkg` 서명** — `pkgbuild`는 서명하지 않는다. 서명 없는 pkg는 다른 Mac의 Gatekeeper에서 차단된다.
5. **공증 제출·staple** — `notarytool submit --wait`, `stapler staple`, `stapler validate` 모두 없음.
6. **`.dmg`** — `hdiutil` 생성, DMG 서명, DMG 공증·staple 전부 없음.
7. **entitlements 정책** — 파일이 없다. 현재 중첩 코드가 없어 필수 entitlement는 확인되지 않았지만, 향후 unsigned dylib을 로드하면 `com.apple.security.cs.disable-library-validation` 검토가 필요하다.
8. **서명 순서/플래그** — 스크립트는 `--deep`을 쓴다(Apple deprecated). 중첩 코드가 없는 현재 번들에서는 동작하지만, 중첩 프레임워크가 생기면 안쪽부터 서명해야 한다.
9. **CI 서명·패키징** — reusable workflow에 단계·시크릿이 없고 아티팩트는 14일 후 사라진다.
10. **버전 단일 출처** — `package_macos.sh`의 `VERSION="0.1.0"`이 `CMakeLists.txt`의 `project(... VERSION 0.1.0)`과 중복이다.
11. **패키지 identity/마이그레이션** — WIP에서 `com.eonaudio.*` → `com.eeflabs.*`로 바뀌었다. 이전 pkg가 없어 동일 제품 업그레이드로 인식되는지 확인할 수 없다.
12. **서명된 패키지의 설치 후 검증** — 서명된 pkg 설치 후 `auval`/`pluginval`/호스트 로드 확인 절차가 문서화되어 있지 않다.

## 6. 자격 증명 확보 후 실행할 정확한 명령

아래는 **준비된 명령**이며 이번 감사에서 실행하지 않았다. 인증서는 login keychain에 있어야 하고, Team ID와 공증 자격 증명이 필요하다. 비밀번호·키는 채팅에 붙이지 말고 keychain 프롬프트로 입력한다.

```bash
export TEAM_ID="<TEAMID>"
export APP_ID="Developer ID Application: <Legal Name> (${TEAM_ID})"
export INSTALLER_ID="Developer ID Installer: <Legal Name> (${TEAM_ID})"
export NOTARY_PROFILE="yinyeng-notary"
```

### 6.1 공증 프로필 (1회, keychain에 기록)

```bash
xcrun notarytool store-credentials "${NOTARY_PROFILE}" \
  --apple-id "<apple-id>" \
  --team-id "${TEAM_ID}" \
  --password "<app-specific-password>"

# 또는 App Store Connect API key
xcrun notarytool store-credentials "${NOTARY_PROFILE}" \
  --key "/path/AuthKey_<KEYID>.p8" \
  --key-id "<KEYID>" \
  --issuer "<ISSUER-UUID>"

xcrun notarytool history --keychain-profile "${NOTARY_PROFILE}"
```

### 6.2 빌드

```bash
ln -sfn "${PWD}" "${TMPDIR:-/tmp}/yinyeng-package-source"
cmake -S "${TMPDIR:-/tmp}/yinyeng-package-source" -B build-package \
  -DCMAKE_BUILD_TYPE=Release -DYINYENG_BUILD_PLUGIN=ON -DYINYENG_ENABLE_WDF=ON
cmake --build build-package --target YinYeng_VST3 YinYeng_AU --parallel
```

### 6.3 번들 서명 (안쪽부터, `--deep` 없이)

```bash
VST3="build-package/YinYeng_artefacts/Release/VST3/YinYeng.vst3"
AU="build-package/YinYeng_artefacts/Release/AU/YinYeng.component"

codesign --force --options runtime --timestamp --sign "${APP_ID}" "${VST3}"
codesign --force --options runtime --timestamp --sign "${APP_ID}" "${AU}"

codesign --verify --deep --strict --verbose=2 "${VST3}"
codesign --verify --deep --strict --verbose=2 "${AU}"
codesign -d --verbose=4 "${VST3}"
codesign -d --entitlements :- "${VST3}"
```

entitlement가 필요하다고 결정된 경우에만 `--entitlements <file>.entitlements`를 추가한다.

### 6.4 서명된 번들로 pkg 생성·서명

```bash
STAGE="$(mktemp -d)"
mkdir -p "${STAGE}/Library/Audio/Plug-Ins/VST3" "${STAGE}/Library/Audio/Plug-Ins/Components"
ditto "${VST3}" "${STAGE}/Library/Audio/Plug-Ins/VST3/YinYeng.vst3"
ditto "${AU}" "${STAGE}/Library/Audio/Plug-Ins/Components/YinYeng.component"

mkdir -p dist
pkgbuild --root "${STAGE}" \
  --identifier com.eeflabs.yinyeng.plugins \
  --version 0.1.0 \
  --install-location / \
  "dist/YinYeng-0.1.0-universal-$(date +%Y%m%d)-unsigned.pkg"

productsign --sign "${INSTALLER_ID}" \
  "dist/YinYeng-0.1.0-universal-$(date +%Y%m%d)-unsigned.pkg" \
  "dist/YinYeng-0.1.0-universal-$(date +%Y%m%d).pkg"

pkgutil --check-signature "dist/YinYeng-0.1.0-universal-$(date +%Y%m%d).pkg"
```

`pkgbuild`는 payload만 만들고 pkg를 서명하지 않는다. `productsign`이 `Developer ID Installer`로 서명한다.

### 6.5 공증·staple (`.pkg`)

```bash
PKG="dist/YinYeng-0.1.0-universal-$(date +%Y%m%d).pkg"

xcrun notarytool submit "${PKG}" \
  --keychain-profile "${NOTARY_PROFILE}" --wait

# Invalid일 때 제출 ID로 로그 확인
xcrun notarytool log "<submission-id>" --keychain-profile "${NOTARY_PROFILE}"

xcrun stapler staple "${PKG}"
xcrun stapler validate "${PKG}"
spctl -a -vvv -t install "${PKG}"
shasum -a 256 "${PKG}" | tee "${PKG}.sha256"
```

### 6.6 `.dmg` 생성·서명·공증·staple

```bash
DMG_ROOT="$(mktemp -d)/YinYeng"
mkdir -p "${DMG_ROOT}"
ditto "${VST3}" "${DMG_ROOT}/YinYeng.vst3"
ditto "${AU}" "${DMG_ROOT}/YinYeng.component"

hdiutil create -volname "YinYeng 0.1.0" -srcfolder "${DMG_ROOT}" \
  -ov -format UDZO "dist/YinYeng-0.1.0-universal-$(date +%Y%m%d).dmg"

DMG="dist/YinYeng-0.1.0-universal-$(date +%Y%m%d).dmg"
codesign --force --timestamp --sign "${APP_ID}" "${DMG}"
xcrun notarytool submit "${DMG}" \
  --keychain-profile "${NOTARY_PROFILE}" --wait
xcrun stapler staple "${DMG}"
xcrun stapler validate "${DMG}"
```

### 6.7 설치 후 검증 (별도 게이트)

```bash
pkgutil --pkg-info com.eeflabs.yinyeng.plugins
codesign --verify --deep --strict --verbose=2 \
  /Library/Audio/Plug-Ins/VST3/YinYeng.vst3
codesign --verify --deep --strict --verbose=2 \
  /Library/Audio/Plug-Ins/Components/YinYeng.component
spctl -a -vvv -t exec /Library/Audio/Plug-Ins/VST3/YinYeng.vst3
auval -v aufx Yy01 EEFL
pluginval --strictness-level 10 --validate \
  /Library/Audio/Plug-Ins/VST3/YinYeng.vst3
```

Gatekeeper가 켜진 깨끗한 Mac에서 `spctl`과 실제 설치를 다시 확인해야 한다. 이 머신은 `assessments disabled`다.

### 6.8 CI에 넣을 때

- `Developer ID Application`/`Installer` 인증서를 GitHub Actions secret으로 주입하고 임시 keychain에 import한다.
- 공증은 App Store Connect API key(`.p8`, key id, issuer)를 secret으로 두고 `notarytool submit --key ...`를 쓴다.
- self-hosted `eon-mac` 러너의 keychain·빌드 캐시에 인증서를 남기지 않도록 job 종료 시 keychain을 삭제한다.
- `ci.yml`은 현재 `contents: read`이므로 릴리스 업로드 권한을 별도 workflow로 분리한다.

## 7. Blocked on user credentials

- **Developer ID Application 인증서 없음** → 번들 서명 불가.
- **Developer ID Installer 인증서 없음** → `.pkg` 서명 불가.
- **Notary 자격 증명/프로필 미확인** → 공증 제출 불가. 저장소에 프로필명이 없어 `notarytool history`를 실행하지 않았다.

이 세 가지는 사용자가 Apple Developer 계정에서 준비해야 한다. 인증서와 자격 증명이 준비되면 §6 명령으로 서명·공증·패키징을 진행할 수 있다. 이 감사만으로는 서명이 성공한다고 말할 수 없다.

## 8. 이 감사가 증명하지 않는 것

- 서명 성공, 공증 수락, staple 성공
- 깨끗한 Mac에서의 Gatekeeper 통과
- `.pkg`/`.dmg` 설치 성공
- 설치 후 REAPER/Ableton 로드, `auval`/`pluginval` 통과
- 음질·청취 품질

## 9. 재현한 읽기 전용 명령

```bash
git status --short
security find-identity -v -p codesigning
security find-identity -v -p basic
security find-certificate -a -c 'Developer ID' -Z
xcodebuild -version
xcrun notarytool --version
xcrun --find stapler
xcrun stapler --help >/dev/null 2>&1; echo $?          # 64
xcrun --find pkgbuild productsign productbuild hdiutil
spctl --status                                          # assessments disabled
find . -maxdepth 4 -name 'YinYeng.vst3'
codesign -dv --verbose=4 "$HOME/Library/Audio/Plug-Ins/VST3/YinYeng.vst3"
codesign -d --entitlements :- "$HOME/Library/Audio/Plug-Ins/VST3/YinYeng.vst3"
codesign --verify --deep --strict --verbose=2 "$HOME/Library/Audio/Plug-Ins/VST3/YinYeng.vst3"
spctl -a -vvv -t install "$HOME/Library/Audio/Plug-Ins/VST3/YinYeng.vst3"
shasum -a 256 "$HOME/Library/Audio/Plug-Ins/VST3/YinYeng.vst3/Contents/MacOS/YinYeng"
```
