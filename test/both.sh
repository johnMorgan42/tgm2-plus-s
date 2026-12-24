#!/bin/bash
# both.sh name inputs frames [pokes] : arcade build against the moved one (MOVED=probe: the one at Saturn addresses)
cd $(dirname $0)/..
mkdir -p /tmp/h; for w in arcade ${MOVED:-moved}; do python3 test/play.py $w $2 /tmp/h/$1_$w $3 $4 > /tmp/h/$1_$w.log 2>&1 & done; wait
echo "== $1"; diff /tmp/h/$1_arcade.log /tmp/h/$1_${MOVED:-moved}.log > /dev/null && cat /tmp/h/$1_arcade.log || head -12 /tmp/h/$1_arcade.log /tmp/h/$1_${MOVED:-moved}.log
python3 test/compare.py /tmp/h/$1_arcade /tmp/h/$1_${MOVED:-moved} build/arcade.elf build/${MOVED:-moved}.elf
