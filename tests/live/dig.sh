#!/bin/bash
# dig.sh N [ENV]: fresh world, dig N squares straight down
N=$1; shift; timeout 300 /tmp/b/world.sh /tmp/b/world1 "$@" 2>&1 | grep -v warning | tail -3
T="0:t928,112;0:w20"; for i in $(seq 1 $N); do T="$T;0:t510,304;0:w100"; done; W=900 /tmp/b/t.sh "$T" | tail -1
