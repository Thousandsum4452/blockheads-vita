#!/bin/bash
# s.sh: newest N shots side by side
cd /tmp/bh-gl; convert $(ls -tr shot-*.png | tail -${1:-1}) ${2:--append} /tmp/b/s.png
