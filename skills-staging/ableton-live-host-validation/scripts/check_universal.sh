#!/usr/bin/env bash
# Verify a macOS plugin bundle is Universal 2 (arm64 + x86_64), including bundled dylibs.
# A universal host binary with a single-arch dependency still fails to load.
#
#   ./check_universal.sh ~/Library/Audio/Plug-Ins/VST3/MyPlugin.vst3
#
# Exits non-zero if any Mach-O binary is missing a required slice.
set -uo pipefail

if [ $# -lt 1 ]; then
    echo "usage: $0 <bundle-or-binary> [more...]" >&2
    exit 2
fi

required=(arm64 x86_64)
failed=0
checked=0

check_binary() {
    local bin="$1"
    local archs
    archs="$(lipo -archs "$bin" 2>/dev/null)" || return 0   # not Mach-O, skip
    [ -z "$archs" ] && return 0
    checked=$((checked + 1))

    local missing=""
    for want in "${required[@]}"; do
        case " $archs " in
            *" $want "*) ;;
            *) missing="$missing $want" ;;
        esac
    done

    if [ -n "$missing" ]; then
        echo "FAIL  $bin"
        echo "      has:    $archs"
        echo "      missing:$missing"
        failed=$((failed + 1))
    else
        echo "ok    $bin  [$archs]"
    fi
}

for target in "$@"; do
    if [ ! -e "$target" ]; then
        echo "FAIL  $target (not found)" >&2
        failed=$((failed + 1))
        continue
    fi

    if [ -d "$target" ]; then
        while IFS= read -r f; do
            check_binary "$f"
        done < <(find "$target" -type f -perm -u+x -o -type f -name '*.dylib' -o -type f -name '*.so' | sort -u)
    else
        check_binary "$target"
    fi
done

echo
if [ "$checked" -eq 0 ]; then
    echo "no Mach-O binaries found - check the path" >&2
    exit 2
fi

if [ "$failed" -ne 0 ]; then
    echo "Universal 2 check FAILED: $failed of $checked binaries incomplete"
    exit 1
fi

echo "Universal 2 check passed: $checked binaries carry arm64 + x86_64"
