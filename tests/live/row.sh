#!/bin/bash
# row.sh SECONDS [ENV]: orders a dozen squares to be dug, one after another, as he does with X; slow pictures (STOP=ms) say what they were made of
S=$1; shift 1; o=/tmp/dg; rm -rf $o; mkdir -p $o/data; cp -r /tmp/b/world1 $o/data/app; cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
T="150:t730,490;300:t730,490;450:t730,490;620:b2,3;700:t928,112"; p=740
for at in 480,304 480,368 544,368 608,368 672,368 736,368 800,368 480,432 544,432 608,432 672,432 736,432 800,432 544,496 608,496 672,496; do T="$T;$p:t$at"; p=$((p+12)); done
env OUT=$o LIMIT=$((S+100)) BH_LOG=1 BH_TOUCH="$T" BH_STOP=${STOP:-20} "$@" sh tests/run_bench.sh $S > $o/log.txt 2>&1
