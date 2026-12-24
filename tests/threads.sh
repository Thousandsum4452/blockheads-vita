#!/bin/sh
# The torture test for threads and locks: calm, then with pauses at the locks (BH_SHAKE), several times.
set -e
cd "$(dirname "$0")/.."
Z=${BENCH_ZLIB:-${BH_HOME:-$HOME/blockheads-dev}/benchlibs/inst}; O=/tmp/bh-threads; mkdir -p $O/data
arm-linux-gnueabihf-gcc -O2 -g -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -I$Z/include -o $O/test bench/test_threads.c \
  src/core/*.c src/loader/*.c src/loader/*.S src/android/*.c src/android/*.S src/platform/bench/plat_bench.c $Z/lib/libz.a -lpthread -lm
for shake in 0 0 0 3000 500; do echo "shake $shake"; BENCH_DIR=$O/data BH_SHAKE=$shake timeout 250 qemu-arm -cpu cortex-a9 -L /usr/arm-linux-gnueabihf $O/test 2>&1 | tail -${LINES_:-7}; done
