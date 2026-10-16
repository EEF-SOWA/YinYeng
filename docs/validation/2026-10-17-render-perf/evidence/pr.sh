#!/bin/bash
cd /tmp/yy-diff; fail=0; cnt=0
for sr in 44100 48000 96000 192000; do for q in 0 1 2; do for fx in two_tone sine silence nonfinite; do
 for side in head parent; do R=/tmp/yy-final-$side/YinYengQualityRender; extra=()
  [ $fx = two_tone ] && extra=(--frequency-hz 9000 --frequency2-hz 11000 --amplitude 0.7)
  [ $fx = sine ] && extra=(--frequency-hz 7000 --amplitude 0.9 --input-db 6)
  $R --output pr/$side-$sr-$q-$fx.wav --fixture $fx --sample-rate $sr --duration-samples 96000 --block-pattern 64,127,256,1,513 --yin 0.8 --yang 0.6 --mix 1.0 --auto-gain true --quality $q "${extra[@]}" >/dev/null 2>pr/err || { echo ERR $side $sr $q $fx; cat pr/err; }
 done; cnt=$((cnt+1)); cmp -s pr/head-$sr-$q-$fx.wav pr/parent-$sr-$q-$fx.wav || { fail=$((fail+1)); echo DIFF $sr $q $fx; }
done; done; done
echo cases=$cnt diffs=$fail
# yin=0 / yang=0 macro gates
for p in "0 1" "1 0" "0 0"; do set -- $p; for side in head parent; do /tmp/yy-final-$side/YinYengQualityRender --output pr/$side-gate-$1$2.wav --fixture drumbus --sample-rate 48000 --duration-samples 96000 --block-pattern 97 --yin $1 --yang $2 --quality 2 >/dev/null; done; cmp -s pr/head-gate-$1$2.wav pr/parent-gate-$1$2.wav && echo gate$1$2 same || echo gate$1$2 DIFF; done

