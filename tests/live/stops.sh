#!/bin/bash
# stops.sh MS: stops around the menus
/tmp/b/again.sh /tmp/b/world1 BH_STOP=$1 | grep "error:"; cd /tmp/b; ./t.sh "0:b2,3;0:w60" >/dev/null; mark() { echo "--- $1"; n=$(wc -l < log.txt); ./t.sh "$2" >/dev/null; sleep 1; tail -n +$n log.txt | grep -aE "\[stop\]" | sed 's/ (this thread had a processor for 0 of them)//; s/in there: saving 0.*menus/menus/' | cut -c1-260; }
for r in 1 2; do mark pause "0:b64,2;0:w60"; mark controls "0:t480,256;0:w60"; mark change "0:b8,2;0:w30;0:b32,2;0:w30"; mark close "0:b2,3;0:w60"; mark resume "0:b64,3;0:w90"
mark options "0:b64,2;0:w60;0:t581,403;0:w40"; mark cheats "0:t480,256;0:w60";  mark sky "0:t480,330;0:w60"; mark lock "0:t320,150;0:w40;0:t650,96;0:w40"; mark closeall "0:b2,3;0:w40;0:b2,3;0:w40;0:b2,3;0:w60"; mark resume "0:b2,3;0:w90"; mark film "0:b136,3;0:w60"; mark filmoff "0:b136,3;0:w60"; done
