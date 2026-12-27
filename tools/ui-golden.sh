#!/usr/bin/env bash
# Not in CTest: CI runners rasterise text differently from the machine that made Tests/golden.
set -euo pipefail

build="${1:?usage: tools/ui-golden.sh <build-dir>}"
root="$(cd "$(dirname "$0")/.." && pwd)"
current="$(mktemp -d)"
trap 'rm -r "$current"' EXIT

"$build/YinYengUIShot" "$current" > /dev/null
status=0
for baseline in "$root"/Tests/golden/*.png; do
    python3 "$root/tools/golden_compare.py" "$baseline" "$current/$(basename "$baseline")" \
        --max-delta=3 --max-percent=0 || status=1
done
exit "$status"
