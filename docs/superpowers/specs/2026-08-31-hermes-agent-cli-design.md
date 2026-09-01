# Hermes Agent CLI 단일 클라우드 프로필 설계

## 목표

Apple Silicon macOS에서 NousResearch Hermes Agent를 공식 CLI 방식으로 설치하고, 클라우드 모델 하나만 사용하는 최소 구성으로 정리한다. Desktop, 메시징 gateway, 로컬 모델, 다중 프로필은 이번 범위에서 제외한다.

## 현재 상태

- `hermes`, `hermes-agent`, `hermes-agent-cli` 실행 파일은 PATH에서 발견되지 않았다.
- `/Users/sungha/.hermes`와 `/Users/sungha/.config/hermes`는 존재하지 않는다.
- `/Users/sungha/.local/bin/hermes-acp`는 존재하지만 내부에서 참조하는
  `/Users/sungha/.hermes/hermes-agent/venv/bin/python` 및
  `/Users/sungha/.hermes/hermes-agent/hermes`가 없다.
- `/Users/sungha/.zshrc`에는 존재하지 않는 `~/.config/hermes/config-local.toml` 및
  `config-cloud.toml` 별칭과 `HERMES_ENABLE_PROJECT_PLUGINS=1`이 남아 있다.
- launchd에 Hermes/Nous 서비스는 확인되지 않았다. 프로세스 목록은 샌드박스 제한으로 완전 검증되지 않았다.
- Yin&Yeng 저장소에는 기존 작업 트리가 더럽다. Hermes 정리 과정은 이 저장소의 소스·빌드·문서를 변경하지 않는다.

## 설계 결정

1. 설치 방식은 공식 `install.sh`를 임시 파일로 내려받아 확인한 뒤 실행한다. 셸 파이프 직접 실행은 사용하지 않는다.
2. 정상 데이터 루트는 `/Users/sungha/.hermes`로 통일한다. 일반 설정은 `config.yaml`, 비밀값은 `.env`, OAuth 상태는 `auth.json`에 둔다.
3. 구형 TOML 별칭은 날짜가 붙은 백업을 먼저 만든 뒤 제거한다. `hermes-acp` 잔여 래퍼는 해시를 기록하고 휴지통으로 이동할 수 있게 격리한다.
4. 프로젝트 플러그인 자동 탐색은 기본 비활성화한다. 필요한 특정 프로젝트에서만 일회성 환경 변수로 켠다.
5. `hermes setup`에서 클라우드 제공자 하나만 인증하고, 최소 설정(선택 도구 없음)으로 시작한다. `--yolo`와 영구 위험 명령 허용 목록은 사용하지 않는다.
6. gateway/launchd는 설치하지 않는다. 실제 동작은 CLI의 짧은 1회 질의와 `doctor`, `config check`로 검증한다.

## 성공 기준

- 새 로그인 셸에서 `command -v hermes`와 `hermes --version`이 성공한다.
- `hermes config path`가 `/Users/sungha/.hermes/config.yaml`을, `hermes config env-path`가 `/Users/sungha/.hermes/.env`를 가리킨다.
- `hermes config check`, `hermes doctor`, `hermes status --all`이 치명적 오류 없이 완료된다.
- 클라우드 제공자에 대해 `hermes -z "Return exactly HERMES_OK"`가 `HERMES_OK`를 반환한다.
- `HERMES_ENABLE_PROJECT_PLUGINS`가 로그인 셸에 전역으로 남아 있지 않고, `hermes gateway` 서비스가 등록되지 않는다.
- 기존 Yin&Yeng 변경과 비-Hermes 비밀값은 보존된다.

## 제외 범위

로컬 llama.cpp/OMLX endpoint 연결, Hermes Desktop, Telegram/Discord/Slack gateway, MCP·커스텀 플러그인 설치, 자동 백업 스케줄, 저장소 커밋은 별도 작업으로 둔다.

