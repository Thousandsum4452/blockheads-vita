#!/bin/sh
# Builds the small part of FFmpeg this port uses for the music (AAC in .mp4):  tools/build_ffmpeg.sh FFMPEG_SOURCE   -> build/ffmpeg
# FFmpeg (LGPL 2.1 or later, https://ffmpeg.org). One change: its tables for transforms of up to 2 million points take 17 MB of
# memory that the Vita does not have to spare; AAC needs 2048 points, so tables beyond 8192 are left empty. "tools/build_ffmpeg.sh FFMPEG_SOURCE bench" builds it for the bench.
set -e
SRC=$(cd "${1:?folder with the FFmpeg source}" && pwd)
cd "$(dirname "$0")/.."
VITASDK=${VITASDK:-${BH_HOME:-$HOME/blockheads-dev}/vitasdk}; OUT=$PWD/build/ffmpeg; T="--cross-prefix=$VITASDK/bin/arm-vita-eabi- --target-os=none"; X="-mfpu=neon -mfloat-abi=hard"
[ "$2" = bench ] && { OUT=${BENCH_FFMPEG:-${BH_HOME:-$HOME/blockheads-dev}/benchlibs/ffmpeg}; T="--cross-prefix=arm-linux-gnueabihf- --target-os=linux"; X=; }
W=$(mktemp -d); cp -r "$SRC" "$W/src"; mkdir "$W/out"; cd "$W/out"
sed -i 's|TABLE_DEF(len, len/4 + 1)|TABLE_DEF(len, (len) > 8192 ? 1 : (len)/4 + 1)|' "$W/src/libavutil/tx_template.c"
grep -q '> 8192 ? 1' "$W/src/libavutil/tx_template.c" || { echo "the tables are not where they were"; exit 1; }
"$W/src/configure" --prefix="$OUT" --enable-cross-compile $T --arch=arm --cpu=cortex-a9 --enable-neon --disable-runtime-cpudetect \
  --extra-cflags="-O2 -ffunction-sections -fdata-sections $X -Wno-error=incompatible-pointer-types -Wno-error=int-conversion -Wno-error=implicit-function-declaration" \
  --disable-programs --disable-doc --disable-network --disable-debug --disable-autodetect --disable-everything --disable-pthreads --enable-static --disable-shared \
  --disable-avdevice --disable-avfilter --disable-swscale --enable-avformat --enable-avcodec --enable-swresample --enable-demuxer=mov --enable-parser=aac --enable-decoder=aac > conf.log 2>&1 || { tail -5 conf.log; exit 1; }
make -j4 > make.log 2>&1 || { tail -20 make.log; exit 1; }
make install >> make.log 2>&1
cd /; ls -la "$OUT/lib" | grep '\.a'
