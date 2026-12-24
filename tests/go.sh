#!/bin/sh
# Bench run plus the lines worth reading: tests/go.sh SECONDS FROM-PATTERN LINES [method patterns to trace...]
S=$1; F=$2; N=$3; shift 3
[ $# -gt 0 ] && export BH_TRACE="$(python3 "$(dirname "$0")/../tools/trace.py" "$@")"
BH_LOG=1 sh "$(dirname "$0")/run_bench.sh" $S > /tmp/bh1.txt 2>&1
grep -E "error:|undefined" /tmp/bh1.txt | head
grep -vE "Mapping ident|\] (stat|access) |crash\]   stack|D \[(thread|epoll|jni)\]|executable map|native methods reg|fscache|meminfo|ALL LIB|nothing to do" /tmp/bh1.txt | sed 's/2026-[0-9-]* [0-9:.]* blockheads\[[0-9a-f:]*\]//' | sed -n "/$F/,\$p" | cut -c1-210 | head -$N
