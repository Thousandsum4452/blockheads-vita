#!/bin/sh
# tour_pad.sh ZOOM FIRST COUNT  (OUT=...). FINGER=X,Y: instead of the buttons a tap there, beside the window
cd "$(dirname "$0")/.."
export OUT=${OUT:-/tmp/bh-080}; L=/tmp/pad-$1-$2.txt
T=$(python3 -c "
t=['150:b1,2','420:b1,2','470:b1,2','630:l255,128,10']
for k in range($3):
    b=700+120*k; d=0 if k%2 else 255
    t+=['%d:t$FINGER'%(b+50)] if '$FINGER' else ['%d:b512,2'%(b+34),'%d:b1024,2'%(b+40),'%d:b2,2'%(b+50)]
print(';'.join(t))")
BH_LOG=1 BH_TOUCH="$T" BH_TOUR_PAD=1 BH_TOUR="700:$1:$2" LIMIT=${LIMIT:-290} sh tests/run_bench.sh $((60+$3*8)) > $L 2>&1
grep -aE "error:|PAD |TOUR.*could|crash\]" $L | cut -c1-170
