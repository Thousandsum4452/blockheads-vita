#!/bin/bash
# digprof.sh N SECONDS [ENV]: digs N squares straight down in a copy of world1, without the live pipe; what slow pictures do is in /tmp/bh-stacks.txt
N=$1 S=$2; shift 2; o=/tmp/dg; rm -rf $o; mkdir -p $o/data; cp -r /tmp/b/world1 $o/data/app; cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
T="150:t730,490;300:t730,490;450:t730,490;620:b2,3;700:t928,112"; p=740; for i in $(seq 1 $N); do T="$T;$p:t510,304"; p=$((p+100)); done
env OUT=$o LIMIT=$((S+100)) BH_LOG=1 BH_TOUCH="$T" BH_STOP=${STOP:-20} "$@" sh tests/run_bench.sh $S > $o/log.txt 2>&1
