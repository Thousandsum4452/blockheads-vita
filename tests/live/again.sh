#!/bin/bash
# again.sh WORLDCOPY [ENV]: fresh start of the live bench with a copy of a saved world, into the world
pkill -f "/tmp/w1/run_game"; sleep 2; rm -f /tmp/b/log.txt; rm -rf /tmp/w1/data/app; cp -r ${1:-/tmp/b/world1} /tmp/w1/data/app; rm -f /tmp/bh-gl/*; shift
(setsid nohup /tmp/b/start.sh /tmp/w1 ${SECS:-1500} "$@" >/dev/null 2>&1 &)
for i in $(seq 1 100); do sleep 1; grep -aqE "error:|ld returned" /tmp/b/log.txt && { grep -aE "error|undefined|multiple" /tmp/b/log.txt; exit 1; }; grep -aq "pictures shown" /tmp/b/log.txt 2>/dev/null && break; done; sleep 9
grep -aE "error:|warning: [^c]" /tmp/b/log.txt | head
for i in 1 2 3 4 5; do W=60 /tmp/b/t.sh "0:t730,490;0:w150" | tail -1; grep -aq "another Blockhead" /tmp/b/log.txt && break; done
W=60 /tmp/b/t.sh "0:w100"
