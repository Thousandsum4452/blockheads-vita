#!/bin/sh
# reopen.sh OUT SECONDS IN_WORLD SEED
cd "$(dirname "$0")/.."; export OUT=$1; L=/tmp/reopen-$(basename $1).txt
env BH_STUCK=1 BH_REOPEN=$3 BH_SEED=$4 BH_SAVE_MS=${SAVE:-3000} $CHK BH_LOG=1 LIMIT=$(($2+60)) sh tests/run_bench.sh $2 > $L 2>&1
grep -aE "error:|crash\]|xception|E \[|STUCK|outlived" $L | head -30 | cut -c1-200; grep -a "REOPEN: left" $L | tail -1; grep -a "BH_LISTS\|BH_PACK" $L | tail -2; grep -a "heap" $L | awk 'NR%10==0' | cut -c1-160
