#!/bin/sh
# only errors and warnings of all sources for the bench
cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
A=${BH_HOME:-$HOME/blockheads-dev}/armhf/root/usr
for f in src/ui/*.c src/game/*.c src/setup/*.c src/platform/bench/plat_bench.c src/core/*.c src/android/*.c src/audio/*.c src/gfx/gl_overlay.c; do case $f in *png_read.c) continue;; esac; [ -f $f ] || continue
 o=/tmp/b/obj/$(echo $f | tr / _).o; mkdir -p /tmp/b/obj; [ $f -ot $o ] && [ -z "$ALL" ] && continue
 arm-linux-gnueabihf-gcc -c -O1 -g -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -I${BH_HOME:-$HOME/blockheads-dev}/benchlibs/inst/include -I$A/include/freetype2 -I$A/include -I${BH_HOME:-$HOME/blockheads-dev}/benchlibs/ffmpeg/include -o $o $f 2>&1 | grep -E "error|warning" | head -${N:-12}; done
