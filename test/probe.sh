#!/bin/bash
# probe.sh inputs frames : after playing for a while, call every routine on its own in both layouts and compare what each does
cd $(dirname $0)/..
python3 -c "
import sys; sys.path.insert(0,'tools'); import os; os.environ['PROG_BIN']='build/prog.bin'
import analyse as A; st=A.analyse(); print('\n'.join('%x'%(o-0x780) for o in sorted(st.func) if o in st.code))" > /tmp/h/funcs
n=$(basename $1)$2; for w in arcade probe; do PROBE=/tmp/h/funcs python3 test/play.py $w $1 /tmp/h/p${n}_$w $2 > /tmp/h/p${n}_$w.log & done; wait
paste -d'|' /tmp/h/p${n}_arcade.probe /tmp/h/p${n}_probe.probe | awk -F'|' '{n++; split($1,a," "); s[a[3]]++; if($1!=$2){d++; if(d<='${SHOW:-25}')print}} END{print n" calls, "d+0" differ"; for(k in s)print k,s[k]}'
