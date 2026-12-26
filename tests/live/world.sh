#!/bin/bash
# world.sh [WORLDCOPY] [ENV]: like again.sh, but quiet; leaves the game in the world with nothing open
w=${1:-/tmp/b/world1}; shift; /tmp/b/again.sh $w "$@" | grep -v "^LIVE"; W=60 /tmp/b/t.sh "0:b2,3;0:w60" >/dev/null; grep -aE " E \[| F \[" /tmp/b/log.txt | head -5
