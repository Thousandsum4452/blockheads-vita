#!/bin/bash
# chain.sh OUT WORLDCOPY SECONDS FIRST LAST [ENV]
O=$1; W=$2; S=$3; A=$4; Z=$5; shift 5; export KEEP=
for s in $(seq $A $Z); do echo "seed $s"; /tmp/b/monkey.sh $O $W $S $s "$@"; cp $O.txt $O.$s.txt; cp $O.txt.monkey $O.$s.monkey; tail -1 $O.txt | cut -c1-150; export KEEP=1; done
echo CHAIN END
