#!/bin/sh
# Makes a world and warps in a Blockhead with the counting graphics (fast): tests/play.sh SECONDS [MORE TOUCHES]
BH_TOUCH="60:t480,480;100:t650,480;140:t650,480;180:t650,480;330:t588,433;430:t480,270;550:t480,430;900:t700,60$2" LIMIT=${LIMIT:-280} sh "$(dirname "$0")/run_bench.sh" $1 > /tmp/bh1.txt 2>&1
grep -E "error:|warning:|^picture|pictures shown|processor|guard\]|crash\]|E \[" /tmp/bh1.txt | cut -c1-230 | tail -${LINES_OUT:-30}
