#!/bin/bash
# view.sh [seconds] : builds viewer discs with captured screens (/tmp/work/SC.BIN from scenes.py), two halves side by side, and compares
cd $(dirname $0)/../..; S=${1:-50}; N=$(($(stat -c %s /tmp/work/SC.BIN) / 45824)); H=$(((N + 1) / 2))
for i in 0 1; do dd if=/tmp/work/SC.BIN of=/tmp/work/SC$i.BIN bs=45824 skip=$((i * H)) count=$H status=none
  make viewer SCENES=/tmp/work/SC$i.BIN 2>&1 | grep -i "error\|undef"; rm -rf build/viewer$i; mv build/viewer build/viewer$i; done
run(){ test/saturn/emu.sh view$1 build/viewer$1/viewer.cue build/viewer$1/MAIN.BIN $S -ss.cart extram4 > /dev/null; }
run 0 & run 1 & wait
for i in 0 1; do dd if=/tmp/work/sc.ref of=/tmp/work/sc$i.ref bs=230400 skip=$((i * H)) count=$H status=none
  tail -n +$((i * H + 1)) /tmp/work/sc.ref.txt | head -$H > /tmp/work/sc$i.txt
  python3 test/saturn/compare.py /tmp/emu/view$i/v.mkv /tmp/work/sc$i.ref /tmp/work/sc$i.txt /tmp/work/cmp$i.png; done
