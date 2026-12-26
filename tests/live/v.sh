#!/bin/bash
# v.sh "TOUCHES" ["TOUCHES" ...]: after each a picture; all in j.png
n=""; i=0; for t in "$@"; do i=$((i+1)); W=${W:-120} /tmp/b/p.sh "$t" v$i; n="$n v$i"; done
python3 /tmp/b/join.py $([ $i = 1 ] && echo 1 || echo 2) $n
grep -aE "crash\]| F \[" /tmp/b/log.txt | tail -3
