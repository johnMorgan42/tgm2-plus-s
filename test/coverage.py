"""coverage.py runprefix... : how much of the program and how many of its pointers the runs exercised (arcade-layout runs)"""
import sys,os
import numpy as np
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H+'/../tools'); os.environ['PROG_BIN']=H+'/../build/prog.bin'
import analyse as A; from layout import *; from analyse import L
cov=0;rc=0
for p in sys.argv[1:]:
    cov=cov|np.fromfile(p+'.cov','u1'); rc=rc|np.fromfile(p+'.rcov','u1')
st=A.analyse(); ex=lambda o:int(cov[o-0x780])&1
n=sum(1 for o in st.code if ex(o)); print('instructions run: %d of %d (%.0f%%)'%(n,len(st.code),100*n/len(st.code)))
fs=[o for o in st.func if o in st.code]; print('routines entered: %d of %d'%(sum(map(ex,fs)),len(fs)))
def isptr(v): u=v&0xdfffffff; return 0x06000000<=u<0x060b19b5 or (0x36304<=u<0xad2c8)
lits=[a for a,k in st.lit.items() if k=='l' and isptr(L(a))]; print('address constants in code used: %d of %d'%(sum(1 for a in lits if cov[a-0x780]&2),len(lits)))
d=[o for s,e in PTRS for o in range(s,e,4) if L(o)]
idx=lambda o:0x100000+0x30c7c+o-INIT[0] if o<CONST[0] else o
print('pointers in data read: %d of %d'%(sum(1 for o in d if rc[idx(o)]),len(d)))
if os.environ.get('UNITS'):
    import glob,re
    for f in sorted(glob.glob(H+'/../build/code_*.s')):
        a,z=[int(x,16) for x in re.search(r'(\w{8})-(\w{8})',open(f).readline()).groups()]
        os_=[o for o in range(a-0x06000000+0x780,z-0x06000000+0x780,2) if o in st.code]; m=sum(map(ex,os_))
        if len(os_)-m>250: print('  %s: %d of %d'%(os.path.basename(f),m,len(os_)))
