#!/bin/bash
# world.sh [WORLDCOPY] [ENV]: like again.sh, but quiet; leaves the game in the world with nothing open; stops when it does not build
w=${1:-/tmp/b/world1}; shift; /tmp/b/again.sh $w "$@" | grep -v "^LIVE"; pgrep -f /tmp/w1/run_game >/dev/null || { echo "NOT RUNNING"; grep -aE "error|undefined" /tmp/b/log.txt | head; exit 1; }
W=60 /tmp/b/t.sh "0:b2,3;0:w60" >/dev/null; grep -aE " E \[| F \[" /tmp/b/log.txt | head -5
