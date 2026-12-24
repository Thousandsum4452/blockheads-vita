#!/bin/sh
# What a picture costs on the Vita's processor: tests/a9.sh "PICTURE:COUNT" "TOUCHES" (OUT: the data folder). Then tools/a9/read.py.
# Needs qemu 8.2 built with --enable-plugins --enable-capstone, and tools/a9/a9.c built with its include/qemu folder.
cd "$(dirname "$0")/.."
export QEMU="${A9_QEMU:-${BH_HOME:-$HOME/blockheads-dev}/qemu-src/qemu-8.2.2/build/qemu-arm} -plugin ${A9_PLUGIN:-${BH_HOME:-$HOME/blockheads-dev}/qemu-src/a9.so}" BH_A9="$1" BH_TOUCH="$2" BH_CFLAGS="-no-pie $BH_CFLAGS" LIMIT=${LIMIT:-560}
sh tests/run_bench.sh 500 > /tmp/a9-run.txt 2>&1
