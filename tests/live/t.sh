#!/bin/bash
# t.sh "TOUCHES;..;0:p1": send, wait until done, pictures to png
n=$(grep -ac "LIVE done" /tmp/b/log.txt); echo "$1" > /tmp/b/fifo
for i in $(seq 1 ${W:-120}); do pgrep -f /tmp/w1/run_game >/dev/null || { echo GONE; exit 1; }; [ $(grep -ac "LIVE done" /tmp/b/log.txt) -gt $n ] && break; sleep 0.5; done
grep -a "LIVE done" /tmp/b/log.txt | tail -1; sleep 1
python3 - <<'P'
from PIL import Image; import glob,os
for f in glob.glob('/tmp/bh-gl/*.ppm'):
    g=f[:-3]+'png'
    if not os.path.exists(g) or os.path.getmtime(g)<os.path.getmtime(f): Image.open(f).save(g); print(g)
P
