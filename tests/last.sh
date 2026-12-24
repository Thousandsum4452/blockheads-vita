#!/bin/sh
# The readable part of the last bench log: tests/last.sh FROM-PATTERN LINES
grep -vE "Mapping ident|googleIdent|\] (stat|access|readlink) |watching|stack\[|D \[(thread|epoll|jni)\]|executable map|native methods reg|fscache|meminfo|ALL LIB|nothing to do|r[0-9]+  [0-9a-f]{8}" /tmp/bh1.txt | sed 's/2026-[0-9-]* [0-9:.]* blockheads\[[0-9a-f:]*\]//' | sed -n "/$1/,\$p" | cut -c1-220 | head -${2:-60}
