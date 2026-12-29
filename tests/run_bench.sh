#!/bin/sh
# Builds and runs the bench. Usage: tests/run_bench.sh [SECONDS] [load]
set -e
cd "$(dirname "$0")/.."
Z=${BENCH_ZLIB:-${BH_HOME:-$HOME/blockheads-dev}/benchlibs/inst}; F=${BENCH_FFMPEG:-${BH_HOME:-$HOME/blockheads-dev}/benchlibs/ffmpeg}; OUT=${OUT:-/tmp/bh-080}; LIBS=${BH_LIBS:-${BH_HOME:-$HOME/blockheads-dev}/blockheads/apk/lib/armeabi-v7a}
mkdir -p $OUT/data/app/files $OUT/data/app/cache $OUT/data/sdcard
# BH_GL=1: real pictures by Mesa in software (ARM Ubuntu packages unpacked in GLROOT)
GLROOT=${GLROOT:-${BH_HOME:-$HOME/blockheads-dev}/armhf/root}; A=$GLROOT/usr/lib/arm-linux-gnueabihf; GLSRC=src/platform/bench/fake_gl.c; Q=
if [ -n "$BH_GL" ]; then
  mkdir -p /tmp/bh-gl; GLSRC="src/platform/bench/real_gl.c src/gfx/measure.c src/gfx/turn.c -Wl,--wrap=glDrawArrays,--wrap=glDrawElements,--wrap=glViewport,--wrap=glScissor,--wrap=glClear,--wrap=glBindFramebuffer -DREAL_GL -I$GLROOT/usr/include $A/libGLESv2.so.2 $A/libEGL.so.1 -Wl,--allow-shlib-undefined"
  Q="-E LD_LIBRARY_PATH=$A -E LIBGL_DRIVERS_PATH=$A/dri -E __EGL_VENDOR_LIBRARY_FILENAMES=$GLROOT/usr/share/glvnd/egl_vendor.d/50_mesa.json -E LIBGL_ALWAYS_SOFTWARE=1 -E EGL_PLATFORM=surfaceless"
fi
# BH_GUARD=N: check for writes past the end of memory blocks at every N-th allocation
# BH_LEAKS=1 with BH_REOPEN=SECONDS: what stays in memory after a world was left
[ -n "$BH_LEAKS" ] && GLSRC="$GLSRC src/platform/bench/leaks.c -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=malloc_usable_size"
[ -n "$BH_GUARD" ] && GLSRC="$GLSRC src/platform/bench/guard.c -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=malloc_usable_size"
# what is written for the NEON unit of the Vita's processor
arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -r -nostdlib -o $OUT/fast.o src/game/png_read.c libs/libdeflate/lib/*.c libs/libdeflate/lib/arm/*.c
arm-linux-gnueabihf-gcc $BH_CFLAGS -O1 -g -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -I$Z/include -o $OUT/run_game bench/run_game.c bench/heavy_world.c bench/sound_trace.c bench/rebuild_trace.c bench/barrier_count.c bench/tile_study.c bench/save_check.c bench/watch.c bench/slow_card.c bench/bag_fuzz.c bench/same.c -Wl,--wrap=fsync,--wrap=write \
  src/core/*.c src/loader/*.c src/loader/*.S src/android/*.c src/android/*.S src/jni/*.c src/audio/*.c src/ui/*.c $(ls src/game/*.c | grep -v png_read) src/setup/*.c src/game/*.S src/gfx/gl_syms.c src/gfx/gl_more.c src/gfx/egl.c src/gfx/still.c src/gfx/effects.c src/gfx/lean.c src/gfx/pairs.c src/gfx/queue.c src/platform/bench/plat_bench.c $OUT/fast.o $GLSRC -I$GLROOT/usr/include/freetype2 -I$GLROOT/usr/include $A/libfreetype.a $A/libpng16.a $A/libbrotlidec.a $A/libbrotlicommon.a $A/libbz2.a $Z/lib/libz.a -I$F/include $F/lib/libavformat.a $F/lib/libavcodec.a $F/lib/libswresample.a $F/lib/libavutil.a -lpthread -lm
ln -sf ${BH_APK:-${BH_HOME:-$HOME/blockheads-dev}/blockheads/game.apk} $OUT/data/game.apk
BENCH_DIR=$OUT/data timeout ${LIMIT:-240} ${QEMU:-qemu-arm} $Q -cpu cortex-a9 -L /usr/arm-linux-gnueabihf $OUT/run_game $LIBS "$@"
