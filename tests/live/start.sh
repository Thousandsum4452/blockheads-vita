#!/bin/bash
# start.sh OUTDIR SECONDS [ENV...]: live bench with pictures
OUT=$1; S=$2; shift 2
rm -f /tmp/b/fifo; mkfifo /tmp/b/fifo; rm -f /tmp/bh-gl/shot-*
cd ${BH_HOME:-$HOME/blockheads-dev}/blockheads-vita
env OUT=$OUT BH_GL=1 BH_LOG=1 LIMIT=$((S+200)) BH_LIVE=/tmp/b/fifo "$@" sh tests/run_bench.sh $S > /tmp/b/log.txt 2>&1
