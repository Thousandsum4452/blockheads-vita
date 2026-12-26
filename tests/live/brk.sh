#!/bin/bash
# brk.sh OUT WORLDCOPY SECONDS [ENV]: opens the world and checks every picture from 700 on (BH_BEHIND) while blocks and walls come and go
o=$1 w=$2 s=$3; shift 3; rm -rf $o; mkdir -p $o/data; cp -r $w $o/data/app; cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
env OUT=$o LIMIT=$((s+100)) BH_GL=1 BH_SIZE=2 BH_BEHIND=1 BH_SEE=700-99999 BH_BREAK=750:4 BH_TOUCH="150:t730,490;300:t730,490;450:t730,490;620:b2,3;700:w1" "$@" sh tests/run_bench.sh $s > $o/log.txt 2>&1
grep -aE "BEHIND|BREAK|buttons around| E \[| F \[|BH_TIME|BH_RAIN|crash" $o/log.txt | cut -c1-200 | tail -${T:-12}
