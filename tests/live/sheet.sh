#!/bin/bash
# sheet.sh COUNT COLUMNS: the newest shots on one sheet
cd /tmp/bh-gl; montage $(ls -tr shot-*.png | tail -$1) -tile $2x -geometry 640x+4+4 /tmp/b/s.png
