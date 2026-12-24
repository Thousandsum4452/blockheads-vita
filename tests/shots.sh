#!/bin/sh
# Real pictures: tests/shots.sh SECONDS "PICTURES,TO,SAVE" ["TOUCHES"]; pictures end up as /tmp/bh-gl/shot-N.png
rm -f /tmp/bh-gl/shot-*
BH_LOG=1 BH_GL=1 BH_SHOT="$2" BH_TOUCH="$3" LIMIT=${LIMIT:-280} sh "$(dirname "$0")/run_bench.sh" $1 > /tmp/bh1.txt 2>&1
grep -E "error:|^picture|saved|pictures shown|crash\] |frame|\[objc\]|E \[" /tmp/bh1.txt | grep -v "NSBlock" | cut -c1-200 | tail -${LINES_OUT:-40}
python3 - <<'PY'
from PIL import Image; import glob
for f in glob.glob('/tmp/bh-gl/*.ppm'): Image.open(f).save(f[:-3]+'png')
PY
