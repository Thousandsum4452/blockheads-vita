#!/bin/bash
# p.sh "TOUCHES" NAME: send, wait, last picture to /tmp/b/NAME.png
W=${W:-90} /tmp/b/t.sh "$1;0:p1" >/dev/null; cp "$(ls -t /tmp/bh-gl/shot-*.png | head -1)" /tmp/b/${2:-s}.png
