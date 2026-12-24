"""Work out which half-words of the program are code, literals, switch tables, padding."""
import struct,sys,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from sh2 import decode
ROM=os.environ.get('PROG_BIN','/tmp/work/prog.bin')
b=open(ROM,'rb').read()
H=lambda o:struct.unpack_from('>H',b,o)[0]
L=lambda o:struct.unpack_from('>I',b,o)[0]
CS,CE=0x780,0x30c7c+0x780      # code image, incl. const at its end
CODE_END=0x30c7c+0x780
BASE=0x06000000
o2a=lambda o:o-0x780+BASE
a2o=lambda a:a-BASE+0x780
# Entry points nothing points to in a way the tracer can see: the start, two interrupt
# handlers (from the vector table) and one unused divide routine behind a shift table.
SEEDS=[CS,a2o(0x602ad12),a2o(0x602ad0e),a2o(0x6030bc4)]
class T:pass
def trace(starts,st,trial=False):
    """st: dict code, lit, tab, func. returns False if something invalid is met"""
    work=list(starts); ok=True
    while work:
        o=work.pop(); 
        while o not in st.code:
            if not(CS<=o<CE) or o in st.pool: return False
            d=decode(H(o),o)
            if d is None: return False
            t,k,X=d; st.code[o]=d
            if k in('l','w','m'):
                if X in st.code or not CS<=X<CE: return False
                st.lit[X]=k
                if k!='m':
                    st.pool.add(X)
                    if k=='l': st.pool.add(X+2)
                    if k=='l' and X+2 in st.code: return False
            if k in('b','bs','bc'):
                if X in st.pool: return False
                work.append(X)
            if k=='bs': st.func.add(X)
            slot=None
            if k in('b','end'):
                s=o+2
                if s not in st.code:
                    d2=decode(H(s),s)
                    if d2 is None or s in st.pool: return False
                    st.code[s]=d2
                    if d2[1] in('l','w'):
                        st.lit[d2[2]]=d2[1]; st.pool.add(d2[2]); 
                        if d2[1]=='l': st.pool.add(d2[2]+2)
                if t.startswith('braf'):
                    # find mova just above
                    p=o-2
                    while st.code.get(p,('','',0))[1]!='m':
                        p-=2
                        if o-p>12: return False
                    tb=st.code[p][2]; e=tb; lo=1<<30; tg=[]
                    # bound from cmp/hs: mov #N,r1 ; cmp/hs r1,r0 ; b?
                    q=p; n=None
                    while p-q<24:
                        q-=2
                        w=H(q)
                        if w>>12==14 and (H(q+2)&0xf00f) in(0x3002,0x3006): n=w&255; break
                    if n is None: print('no bound %x'%o); return False
                    for i in range(n):
                        X=o+4+H(tb+i*2); st.pool.add(tb+i*2); st.tab[tb+i*2]=(o+4,X); work.append(X)
                break
            o+=2
    return True
def clone(s):
    n=T(); n.code=dict(s.code);n.lit=dict(s.lit);n.pool=set(s.pool);n.func=set(s.func);n.tab=dict(s.tab);return n
def attempt(st,o):
    n=T(); n.code=dict(st.code);n.lit=dict(st.lit);n.pool=set(st.pool);n.func=set(st.func);n.tab=dict(st.tab)
    if trace([o],n): n.func.add(o); return n
    return None
def analyse(verbose=False):
    st=T(); st.code={};st.lit={};st.pool=set();st.func=set(SEEDS);st.tab={}
    assert trace(st.func,st)
    bad=set()
    def ptrs():
        for a,k in list(st.lit.items()):
            if k=='l': yield L(a)
    while 1:
        ch=False
        for v in set(ptrs()):
            v&=0xdfffffff; o=v-BASE+CS
            if BASE<=v<BASE+CE-CS and v%2==0 and o not in st.code and o not in st.pool and o not in bad:
                n=attempt(st,o)
                if n: st=n; ch=True
                else: bad.add(o)
        if ch: continue
        # gaps: first non-padding half-word after a known item
        o=CS; prev=True
        while o<CODE_END:
            if o in st.code or o in st.pool: o+=2; continue
            s=o
            if H(s) in(0xffff,): o+=2; continue
            n=attempt(st,s) if s not in bad else None
            if n:
                st=n; ch=True; continue
            bad.add(s)
            while o<CODE_END and o not in st.code and o not in st.pool: o+=2
        if not ch: break
    st.bad=bad
    return st
if __name__=='__main__':
    st=analyse()
    cov=set(st.code)|st.pool
    o=CS;g=[]
    while o<CE:
        if o in cov: o+=2; continue
        s=o
        while o<CE and o not in cov:o+=2
        if o-s!=2 or H(s)!=0xffff: g.append((s,o-s))
    print('code',len(st.code)*2,'pool',len(st.pool)*2,'gaps',len(g),sum(x[1] for x in g),'funcs',len(st.func),'tabs',len(st.tab))
    print('not code:',[hex(x) for x in sorted(st.bad)])
    for s,n in g: print('%x+%x %08x: %s'%(s,n,o2a(s),b[s:s+min(n,40)].hex(' ',2)))
