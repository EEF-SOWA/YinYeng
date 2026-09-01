# Hermes Agent CLI 단일 클라우드 프로필 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Apple Silicon macOS에 공식 Hermes Agent CLI를 설치하고, 단일 클라우드 프로필·최소 권한·검증 가능한 기본값으로 정리한다.

**Architecture:** 설치 런타임과 사용자 상태를 `/Users/sungha/.hermes`에 단일화한다. `config.yaml`에는 비밀이 아닌 설정만, `.env`와 `auth.json`에는 자격 증명만 둔다. 구형 셸 별칭과 잔여 래퍼를 백업 후 격리하고, gateway·프로젝트 플러그인은 기본적으로 끈다.

**Tech Stack:** macOS Apple Silicon, zsh, 공식 Hermes Agent `install.sh`, Hermes CLI (`setup`, `config`, `doctor`, `status`, `auth`), HTTPS API provider.

---

## 작업 전 불변 조건

- 작업 디렉터리 `/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng`의 기존 수정·미추적 파일은 읽기만 한다.
- `/Users/sungha/.zshrc`, `/Users/sungha/.zprofile`, `/Users/sungha/.profile`, `/Users/sungha/.local/bin/hermes-acp`를 변경하기 전 각각 백업한다.
- `OPENROUTER_API_KEY`, `ANTHROPIC_API_KEY`, `SOLDCOMPS_API_KEY` 등 기존 비밀값의 값은 출력하거나 이동하지 않는다. `SOLDCOMPS_API_KEY`는 Hermes 정리 대상이 아니다.
- `/Users/sungha/.hermes`가 새로 나타나면 파일 목록·권한·크기만 확인하고 토큰 내용은 열람하지 않는다.

### Task 1: 현재 상태 스냅샷과 백업

**Files:**
- Read: `/Users/sungha/.zshrc`, `/Users/sungha/.zprofile`, `/Users/sungha/.profile`
- Read: `/Users/sungha/.local/bin/hermes-acp`
- Create: `/Users/sungha/.codex/backups/hermes-agent-2026-08-31/` 아래 백업 파일

- [ ] **Step 1: 저장소와 Hermes 흔적을 스냅샷한다**

```bash
cd "/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng"
git status --short --branch
for tool_name in hermes hermes-agent hermes-agent-cli hermes-acp; do
  tool_path=$(command -v "$tool_name" 2>/dev/null || true)
  [ -n "$tool_path" ] && echo "$tool_name $tool_path" || echo "$tool_name absent"
done
for target in \
  "/Users/sungha/.hermes" \
  "/Users/sungha/.config/hermes" \
  "/Users/sungha/.local/bin/hermes-acp"; do
  [ -e "$target" ] && /bin/ls -ld "$target" || echo "absent $target"
done
```

Expected: `hermes` 계열 본 명령은 absent이고, 기존 저장소 변경 목록은 설치 전후 동일하다.

- [ ] **Step 2: 셸 파일과 잔여 래퍼를 백업한다**

```bash
backup_dir="/Users/sungha/.codex/backups/hermes-agent-2026-08-31"
mkdir -p "$backup_dir"
for shell_file in /Users/sungha/.zshrc /Users/sungha/.zprofile /Users/sungha/.profile; do
  [ -f "$shell_file" ] && cp -p "$shell_file" "$backup_dir/$(basename "$shell_file")"
done
if [ -f /Users/sungha/.local/bin/hermes-acp ]; then
  cp -p /Users/sungha/.local/bin/hermes-acp "$backup_dir/hermes-acp"
  shasum -a 256 /Users/sungha/.local/bin/hermes-acp | tee "$backup_dir/hermes-acp.sha256"
fi
```

Expected: 백업 디렉터리와 세 개의 셸 백업, 존재할 경우 래퍼 백업 및 SHA-256 기록이 생성된다.

### Task 2: 구형 셸 설정과 끊어진 래퍼를 정리한다

**Files:**
- Modify: `/Users/sungha/.zshrc` — `hermes-local`, `hermes-cloud`, 전역 `HERMES_ENABLE_PROJECT_PLUGINS` 줄만 제거
- Modify: `/Users/sungha/.zprofile`, `/Users/sungha/.profile` — Hermes 전용 주석은 일반 사용자 바이너리 PATH 주석으로 바꾸되 PATH 줄은 보존
- Move: `/Users/sungha/.local/bin/hermes-acp` → `/Users/sungha/.Trash/hermes-acp-2026-08-31` (죽은 구형 래퍼로 확인된 경우에만)

- [ ] **Step 1: 제거 대상이 정확히 일치하는지 확인한다**

```bash
/usr/bin/grep -nE 'alias hermes-(local|cloud)|HERMES_ENABLE_PROJECT_PLUGINS' /Users/sungha/.zshrc
/usr/bin/grep -n 'Hermes Agent' /Users/sungha/.zprofile /Users/sungha/.profile
```

Expected: 위에서 확인한 구형 별칭·전역 플러그인 줄만 매칭된다. 다른 줄이 매칭되면 편집을 중지하고 해당 줄을 별도로 검토한다.

- [ ] **Step 2: 정확한 줄만 삭제하고 PATH는 유지한다**

`apply_patch`로 `/Users/sungha/.zshrc`에서 `alias hermes-local=...`, `alias hermes-cloud=...`, `export HERMES_ENABLE_PROJECT_PLUGINS=1` 세 줄과 해당 헤더 주석만 삭제한다. `.zprofile`과 `.profile`에서는 `# Hermes Agent — ensure ~/.local/bin is on PATH` 주석을 `# User-local executables`로 바꾸고 `export PATH="$HOME/.local/bin:$PATH"` 줄은 그대로 둔다. `SOLDCOMPS_API_KEY`와 다른 PATH·NVM·Homebrew 줄은 변경하지 않는다.

Expected: 새 셸에서 `hermes-local`·`hermes-cloud` 별칭이 없고, `~/.local/bin`은 여전히 PATH에 있다.

- [ ] **Step 3: 설치 전부터 남아 있던 죽은 래퍼만 휴지통으로 이동한다**

```bash
if [ -f /Users/sungha/.local/bin/hermes-acp ] && \
   /usr/bin/grep -q '/Users/sungha/.hermes/hermes-agent' /Users/sungha/.local/bin/hermes-acp; then
  mkdir -p /Users/sungha/.Trash
  mv /Users/sungha/.local/bin/hermes-acp /Users/sungha/.Trash/hermes-acp-2026-08-31
fi
```

Expected: 기존 죽은 래퍼만 복구 가능한 휴지통 경로로 이동하고, 다른 `hermes-acp` 파일은 건드리지 않는다.

### Task 3: 공식 CLI를 설치한다

**Files:**
- Create/Modify: `/Users/sungha/.hermes/` (공식 설치기가 관리)
- Create/Modify: `/Users/sungha/.local/bin/hermes` (공식 설치기가 관리)
- Temporary: `/tmp/hermes-agent-install-<random>/install.sh`

- [ ] **Step 1: 공식 설치 스크립트를 임시 파일로 받는다**

```bash
install_tmp=$(mktemp -d /tmp/hermes-agent-install.XXXXXX)
printf '%s\n' "$install_tmp" > /tmp/hermes-agent-install.path
curl -fsSL https://hermes-agent.nousresearch.com/install.sh -o "$install_tmp/install.sh"
test -s "$install_tmp/install.sh"
head -5 "$install_tmp/install.sh"
shasum -a 256 "$install_tmp/install.sh" | tee "$install_tmp/install.sh.sha256"
```

Expected: HTTPS 다운로드가 성공하고 파일이 비어 있지 않으며, 헤더와 로컬 SHA-256이 기록된다. 공식 URL이 아니거나 다운로드가 실패하면 실행하지 않는다.

- [ ] **Step 2: 설치기를 실행한다**

```bash
install_tmp=$(/bin/cat /tmp/hermes-agent-install.path)
/bin/bash "$install_tmp/install.sh"
```

Expected: 설치기가 `/Users/sungha/.hermes/hermes-agent`와 사용자 명령 래퍼를 만들고, 오류 없이 종료된다. 설치 중 기존 셸 파일을 자동 수정했다면 Task 1 백업과 diff를 비교해 비-Hermes 줄을 복원한다.

- [ ] **Step 3: 새 로그인 셸에서 명령을 확인한다**

```bash
/opt/homebrew/bin/zsh -lic 'command -v hermes && hermes --version'
```

Expected: `hermes`가 `/Users/sungha/.local/bin/hermes` 또는 공식 설치기가 안내한 사용자 경로에서 발견되고 버전이 출력된다.

### Task 4: 단일 클라우드 프로필과 최소 설정을 만든다

**Files:**
- Create/Modify: `/Users/sungha/.hermes/config.yaml`
- Create/Modify: `/Users/sungha/.hermes/.env` 또는 `/Users/sungha/.hermes/auth.json`

- [ ] **Step 1: 설정 경로를 확인한다**

```bash
hermes config path
hermes config env-path
hermes profile list
```

Expected: 기본 경로가 `/Users/sungha/.hermes/config.yaml`과 `/Users/sungha/.hermes/.env`이고, 별도 프로필을 만들지 않은 단일 기본 프로필이 보인다.

- [ ] **Step 2: 설정 마법사를 최소 모드로 실행한다**

```bash
hermes setup
```

마법사에서는 클라우드 제공자 하나만 선택한다. 이미 사용 가능한 유효한 키가 있으면 그 제공자를 우선 사용하고, 없으면 사용자가 보유한 공식 OAuth/API 키 제공자 하나를 인증한다. 마법사가 제공하는 “최소 agent / 선택 기능 비활성화” 경로를 선택하고, Desktop·gateway·로컬 endpoint·추가 플러그인은 선택하지 않는다.

Expected: 모델 provider와 모델이 하나만 설정되고, 비밀값은 `.env` 또는 `auth.json`에만 저장된다. 자격 증명이 없으면 이 단계에서 중지하고 키를 준비한 뒤 재개한다.

- [ ] **Step 3: 위험 실행 기본값을 확인한다**

```bash
hermes config show | /usr/bin/grep -E 'terminal|approvals|command_allowlist|memory|display' || true
hermes auth list
```

Expected: 이 검증 명령에는 `--yolo`를 사용하지 않고, 영구 `command_allowlist`가 비어 있거나 존재하지 않으며, auth 출력에는 provider 이름/상태만 보이고 토큰 원문은 보이지 않는다. `HERMES_ENABLE_PROJECT_PLUGINS`는 로그인 셸에서 설정하지 않는다.

### Task 5: 실제 CLI 동작과 보안 경계를 검증한다

**Files:**
- Read: `/Users/sungha/.hermes/config.yaml`, `/Users/sungha/.hermes/.env`, `/Users/sungha/.hermes/logs/`
- Read: `/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng` git status

- [ ] **Step 1: 오프라인 설정 검사를 실행한다**

```bash
hermes config check
hermes doctor
hermes status --all
```

Expected: 설정 누락·의존성 오류가 없고, gateway가 실행 중이 아님을 확인한다. 경고가 남으면 해당 항목을 해결하기 전 다음 단계로 진행하지 않는다.

- [ ] **Step 2: 짧은 실제 클라우드 질의를 실행한다**

```bash
hermes -z 'Return exactly HERMES_OK'
```

Expected: 출력이 `HERMES_OK`이고, 인증·provider·context 오류가 없다. 이 단계만 실제 API 사용량을 발생시킨다.

- [ ] **Step 3: 새 셸과 프로젝트 격리를 확인한다**

```bash
/opt/homebrew/bin/zsh -lic 'command -v hermes; hermes --version; alias hermes-local 2>/dev/null || true; alias hermes-cloud 2>/dev/null || true; env | /usr/bin/grep -E "^HERMES_ENABLE_PROJECT_PLUGINS=" || true'
/usr/bin/grep -RIl 'HERMES_ENABLE_PROJECT_PLUGINS' /Users/sungha/.zshrc /Users/sungha/.zprofile /Users/sungha/.profile 2>/dev/null || true
git -C "/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng" status --short --branch
```

Expected: `hermes`와 버전이 정상이고, 두 구형 별칭과 전역 플러그인 변수가 출력되지 않으며, Yin&Yeng의 사전 작업 트리와 차이가 없다.

- [ ] **Step 4: gateway 미설치를 확인한다**

```bash
/usr/bin/ls -1 /Users/sungha/Library/LaunchAgents 2>/dev/null | /usr/bin/grep -i hermes || true
/usr/bin/grep -RIl -i 'hermes\|nous' /Users/sungha/Library/LaunchAgents 2>/dev/null || true
```

Expected: Hermes/Nous launchd 항목이 없다.

### Task 6: 유지보수 경계를 문서화한다

**Files:**
- Create: `/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng/docs/superpowers/plans/2026-08-31-hermes-agent-cli.md` (this plan)

- [ ] **Step 1: 업데이트 전 점검 명령을 고정한다**

```bash
hermes update --check
hermes doctor
```

Expected: 업데이트 가능 여부만 확인하고 자동 변경은 하지 않는다.

- [ ] **Step 2: 수동 업데이트와 백업 순서를 기록한다**

```bash
hermes backup
hermes update
hermes doctor
```

Expected: 백업 성공 후에만 업데이트하고, 업데이트 뒤 `doctor`가 통과한다. `.env`와 `auth.json`은 git에 넣지 않는다.

- [ ] **Step 3: 완료 기준을 확인한다**

모든 Task 1–5의 Expected 결과를 다시 대조한다. 하나라도 충족하지 못하면 “완료”로 보고하지 않고, 실패한 명령과 다음 복구 단계를 기록한다.

## 검증 근거

- 공식 Quickstart: https://github.com/NousResearch/hermes-agent/blob/main/website/docs/getting-started/quickstart.md
- 공식 CLI 명령/플래그: https://github.com/NousResearch/hermes-agent/blob/main/website/docs/reference/cli-commands.md
- 공식 프로필·데이터 격리: https://github.com/NousResearch/hermes-agent/blob/main/website/docs/user-guide/profiles.md
- 공식 보안·승인·컨테이너: https://github.com/NousResearch/hermes-agent/blob/main/website/docs/user-guide/security.md
