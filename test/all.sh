#!/bin/bash
# all.sh sim|mame|probe : the full checks (needs MAME for "mame"; about a minute and a half each on 4 cores)
cd $(dirname $0)/..; mkdir -p /tmp/in /tmp/h /tmp/mame; export LEVELS=1
[ -f /tmp/rom/tgm2p.default.nv ] || (mkdir -p /tmp/rom; cd /tmp/rom; unzip -qo ${ROMZIP:?})
F=12000
for m in 0 1 2 3; do python3 test/inputs.py /tmp/in/m$m $F $m menu=$m; done
python3 test/inputs.py /tmp/in/m4 $F 9 menu=0 players=2; python3 test/inputs.py /tmp/in/svc $F 9 service=1; head -c 48000 /dev/zero | tr '\0' '\377' > /tmp/in/demo
two(){ (test/both.sh $1 /tmp/in/$1 $F & test/both.sh $2 /tmp/in/$2 $F & wait) | grep -v "^frame [0-9]* levels\|^$\|^==>"; }
mrun(){ n=$1; shift; env "$@" test/run.sh build/arcade.rom a_$n 06060000 >/dev/null; env "$@" test/run.sh build/moved.rom m_$n 06066a00 >/dev/null; echo "== $n"; python3 test/compare.py /tmp/mame/a_$n/t /tmp/mame/m_$n/t build/arcade.elf build/moved.elf; }
case $1 in
sim) export MOVED=probe; ASSIST=9 two m0 m1; ASSIST=9 two m2 m3; ASSIST=7 two m4 svc; F=12000 test/both.sh demo /tmp/in/demo $F | grep -v levels;;
mame) export FRAMES=9000; mrun demo DEMO=1 & mrun norm SEED=1 & mrun down2 SEED=2 DOWN=2 & mrun vs SEED=3 VS=1 & wait;;
probe) export SHOW=0; ASSIST=9 test/probe.sh /tmp/in/m3 3000 & sleep 0; wait; ASSIST=7 test/probe.sh /tmp/in/m4 5000;;
esac
