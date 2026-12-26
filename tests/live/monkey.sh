#!/bin/bash
# monkey.sh OUT WORLDCOPY SECONDS SEED [ENV]
O=$1; W=$2; S=$3; SEED=$4; shift 4; F=$O.fifo; L=$O.txt
[ -n "$KEEP" ] || rm -rf $O; mkdir -p $O/data; [ -n "$KEEP" ] || cp -r $W $O/data/app; rm -f $F; mkfifo $F; rm -f $L
cd ${SRC:-${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita}
(env OUT=$O LIMIT=$((S+240)) BH_LIVE=$F BH_LOG=1 BH_TYPE=brick "$@" sh tests/run_bench.sh $((S+200)) > $L 2>&1 &)
for i in $(seq 1 150); do sleep 1; grep -aqE "error:|ld returned" $L && { grep -a "error" $L; exit 1; }; grep -aq "LIVE" $L && break; [ $i -gt 25 ] && grep -aq "pictures shown\|\[menu\|loadWorld" $L && break; done; sleep 12
timeout $((S+120)) python3 /tmp/b/monkey.py $F $L $S $SEED
pkill -f "$O/run_game"; sleep 1
grep -aE "crash\]|xception|WRONG| E \[|unrecognized|GUARD:|STUCK" $L | sort | uniq -c | sort -rn | cut -c1-200 | head -20
