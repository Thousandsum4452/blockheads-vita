#!/bin/bash
# fuzz.sh OUT CREATIVE SEED MASK SECONDS TOUCHES [ENV]
O=$1; rm -rf $O/data; mkdir -p $O/data; cp -r /tmp/b/world1 $O/data/app; [ $2 = 1 ] && cp /tmp/w0/data/creative.txt $O/data/
cd ${SRC:-${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita}; S=$5
env OUT=$O LIMIT=$((S+260)) BH_LOG=1 BH_TOUCH="100:t730,490;300:t730,490;450:t700,200;$6" BH_GIVE="700:115,1;84,2;199,40;8,2;61,99;17,60;12,1" BH_FUZZ=1100,$S,$4 BH_SEED=$3 "${@:7}" sh tests/run_bench.sh $((S+90)) > $O.txt 2>&1
grep -aE "error:|WRONG|crash\]|FUZZ:| E \[" $O.txt | grep -v ld.so | cut -c1-260 | head -${N:-12}
