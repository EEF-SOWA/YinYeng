#!/bin/bash
# build_lg.sh <build-dir> <source-dir> <output-binary>
set -e
BUILD="$1"; SRC="$2"; OUT="$3"
JUCE_MODULES="${JUCE_MODULES:-/Users/sungha/JUCE/modules}"
FRAMEWORKS="-framework CoreFoundation -framework CoreServices -framework Foundation -framework AppKit -framework Cocoa -framework IOKit -framework Security -framework Accelerate -framework AudioToolbox -framework CoreAudio -framework CoreMIDI -framework AVFoundation -framework CoreVideo -framework QuartzCore -framework CoreImage -framework CoreGraphics -framework CoreText -framework Metal -framework VideoToolbox -framework CoreMedia -framework OpenGL"
JUCE_LIBS=$(find "$BUILD" -name "libjuce_*.a" | tr '\n' ' ')
c++ -std=c++20 -O2 -arch arm64 -arch x86_64 -DNDEBUG -o "$OUT" tooling/t9_harness.cpp \
  -I"$SRC/Source" -I"$BUILD/_deps/eon-platform-src" -I"$BUILD/YinYeng_artefacts/JuceLibraryCode" -I"$JUCE_MODULES" \
  -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_ARM_NEON=1 -DJUCE_WEB_BROWSER=0 -DJUCE_USE_CURL=0 \
  "$BUILD/YinYeng_artefacts/Release/libYinYeng_SharedCode.a" "$BUILD/libYinYengDSP.a" \
  $JUCE_LIBS $FRAMEWORKS
