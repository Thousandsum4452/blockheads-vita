#!/bin/bash
# sw.sh OUT SECONDS SEED [ENV]
O=$1; S=$2; SEED=$3; shift 3; F=$O.fifo; L=$O.txt; rm -rf $O; mkdir -p $O/data; cp -r /tmp/b/world1 $O/data/app; rm -f $F $L; mkfifo $F; cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
(env OUT=$O LIMIT=$((S+260)) BH_LIVE=$F BH_LOG=1 "$@" sh tests/run_bench.sh $((S+240)) > $L 2>&1 &)
for i in $(seq 1 150); do sleep 1; grep -aq "error:" $L && exit 1; [ $i -gt 25 ] && grep -aq "pictures shown" $L && break; done; sleep 10
python3 - $F $L <<'P'
import sys,time
f,l=sys.argv[1:]
for i in range(4):
    n=open(l,'rb').read().count(b'LIVE done'); open(f,'w').write("0:t730,490;0:w300\n")
    t=time.time()
    while open(l,'rb').read().count(b'LIVE done')==n and time.time()-t<100: time.sleep(.3)
    if b'step 8' in open(l,'rb').read() or b'another Blockhead' in open(l,'rb').read(): break
P
timeout $((S+150)) python3 /tmp/b/switches.py $F $L $S $SEED; pkill -f "$O/run_game"; sleep 1
echo "seed $SEED: $(grep -ac 'look, in' $L) looks ($(grep -a 'look, in' $L | grep -c 'in a world') in a world), $(grep -ac aiming $L) fps"; grep -aE "crash\]| E \[|GUARD:|unrecognized|OUT OF|still in use" $L | sort | uniq -c | head
