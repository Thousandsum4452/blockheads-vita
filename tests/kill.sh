#!/bin/sh
# Is the world on the card complete after a hard stop at any moment? kill.sh OUT TIMES [FIRST_SEED]: plays with random buttons, saves every two seconds onto a
# slow card (BH_CARD) and is stopped with kill -9 somewhere between second FROM and TO. Then the database on the card must be, key for key, one that the
# game had in memory right after a save (BH_COMMITS=1), and the game must be able to open it: the next round goes on with it.
cd "$(dirname "$0")/.."; export OUT=$1; L=/tmp/h2/kill-$(basename $1).txt; good=0; from=${FROM:-24}; to=${TO:-60}
for i in $(seq 1 $2); do
  seed=$((${3:-1} + i)); after=$(python3 -c "import random; random.seed($seed); print('%.2f' % random.uniform($from, $to))")
  mkdir -p $OUT/data/commits; mv $OUT/data/commits $OUT/commits-$(date +%s%N)
  LIMIT="-s KILL $after" BH_COMMITS=1 BH_SEED=$seed BH_FUZZ=230,400 BH_SAVE_MS=${SAVE:-2000} BH_CARD=${CARD-600} BH_TOUCH="150:b1,2" sh tests/run_bench.sh 500 > $L 2>&1
  python3 tests/commits.py $OUT/data "$after" || echo "SEED $seed"
  grep -a "crash\]\|xception\|did not take" $L | head -3
done
