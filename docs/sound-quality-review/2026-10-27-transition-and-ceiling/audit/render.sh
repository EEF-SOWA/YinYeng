#!/usr/bin/env bash
# Regenerate the listening-gate A/B renders.
#
# Usage: ./render.sh <base-tree> <base-build-dir> <candidate-tree> <candidate-build-dir>
#
#   <base-tree>          checkout of the reference commit (2026-10-27 baseline)
#   <base-build-dir>     a configured CMake build directory for that tree
#   <candidate-tree>     tree under test
#   <candidate-build-dir> its configured CMake build directory
#
# Both builds must already exist: this script only compiles the renderer and
# runs it. Building the plug-in itself is the normal CMake step from README.
set -euo pipefail

if [ "$#" -ne 4 ]; then
    sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
fi

BASE_TREE="$1"; BASE_BUILD="$2"; NEW_TREE="$3"; NEW_BUILD="$4"
HERE="$(cd "$(dirname "$0")" && pwd)"
PACKAGE="$(cd "$HERE/.." && pwd)"
AUDIO="$PACKAGE/audio"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

build_renderer() {
    local tree="$1" build="$2" out="$3"
    local juce_modules="${JUCE_MODULES:-$HOME/JUCE/modules}"
    local frameworks=(
        -framework CoreFoundation -framework CoreServices -framework Foundation
        -framework AppKit -framework Cocoa -framework IOKit -framework Security
        -framework Accelerate -framework AudioToolbox -framework CoreAudio
        -framework CoreMIDI -framework AVFoundation -framework CoreVideo
        -framework QuartzCore -framework CoreImage -framework CoreGraphics
        -framework CoreText -framework Metal -framework VideoToolbox
        -framework CoreMedia -framework OpenGL
    )
    local juce_libs=()
    while IFS= read -r lib; do juce_libs+=("$lib"); done < <(find "$build" -name 'libjuce_*.a')
    clang++ -std=c++20 -O2 -arch arm64 -arch x86_64 -DNDEBUG \
        -o "$out" "$HERE/listengate.cpp" \
        -I"$tree/Source" -I"$build/_deps/eon-platform-src" \
        -I"$build/YinYeng_artefacts/JuceLibraryCode" -I"$juce_modules" \
        -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_WEB_BROWSER=0 -DJUCE_USE_CURL=0 \
        "$build/YinYeng_artefacts/Release/libYinYeng_SharedCode.a" \
        "$build/libYinYengDSP.a" \
        "${juce_libs[@]}" "${frameworks[@]}"
}

build_renderer "$BASE_TREE" "$BASE_BUILD" "$WORK/render-base"
build_renderer "$NEW_TREE" "$NEW_BUILD" "$WORK/render-new"

mkdir -p "$AUDIO"
for scenario in dry-unity dry-unity-normal colour-control colour-hot \
                switch-up switch-down switch-dry ref-dry ref-high; do
    "$WORK/render-base" "$scenario" "$AUDIO/base-$scenario.wav" | sed 's/^/base /'
    "$WORK/render-new" "$scenario" "$AUDIO/new-$scenario.wav" | sed 's/^/new  /'
done

python3 "$HERE/analyse.py"
