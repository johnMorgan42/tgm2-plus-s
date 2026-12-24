#!/bin/bash
# ptrace.sh inputs frames fn:trial... : show where these probe calls first go different ways in the two layouts
export PTRACE="$(printf '%s,' "${@:3}")" SHOW=0; cd $(dirname $0)/..; test/probe.sh $1 $2 >/dev/null; n=$(basename $1)$2
python3 - $n "${@:3}" <<'P'
import sys
for k in sys.argv[2:]:
    f=k.split(':')[0]; a,b=[open('/tmp/h/p%s_%s.%s.trace'%(sys.argv[1],w,f)).read().split('\n') for w in('arcade','probe')]
    i=next((i for i in range(min(len(a),len(b))) if a[i]!=b[i]),0)
    print('==',k,'step',i); print('\n'.join('%-34s %s'%(x,y) for x,y in zip(a[max(0,i-3):i+1],b[max(0,i-3):i+1])))
P
