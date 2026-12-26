#!/bin/sh
# tour.sh ZOOM: the tour at that camera distance, two sheets
cd "$(dirname "$0")/.."
P=$(python3 -c "print(' '.join(str(700+60*k+50) for k in range(37)))"); export OUT=/tmp/bh-080
BH_TOUR="700:$1" LIMIT=${LIMIT:-290} sh tests/shots.sh ${SECS:-220} "$P" "150:b1,2;630:l255,128,10" > /tmp/s.txt 2>&1; grep -aE "error:|TOUR|crash\] mem" /tmp/bh1.txt | cut -c1-150
python3 tests/tour_sheet.py /tmp/bh-gl/tour1.png 0,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19; python3 tests/tour_sheet.py /tmp/bh-gl/tour2.png 20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35
