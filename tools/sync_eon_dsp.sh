#!/bin/sh
# Snapshot the shared eon_dsp core into this project.
#
# eon_dsp is a framework-free (no JUCE) DSP core shared across EON plugin
# projects; the source repository stays the single source of truth and this
# script only vendors the headers Yin&Yeng compiles against. Run it after the
# upstream core lands a change, then rebuild and re-run CTest.
#
# usage: tools/sync_eon_dsp.sh /path/to/eon_dsp
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
source_dir=${1:?usage: $0 /path/to/eon_dsp}
dest_dir="$project_dir/third_party/eon_dsp"

test -d "$source_dir/.git"
test -f "$source_dir/Dsp/Adaa.h"

headers='Adaa Measure Oversampling Rng RtGuard Solvers Stages Transformer Triode Wdf Zdf'

mkdir -p "$dest_dir/Dsp"
for header in $headers; do
    test -f "$source_dir/Dsp/$header.h"
    cp "$source_dir/Dsp/$header.h" "$dest_dir/Dsp/$header.h"
done

git -C "$source_dir" rev-parse HEAD > "$dest_dir/REVISION"
printf 'Synced eon_dsp at %s\n' "$(cat "$dest_dir/REVISION")"
