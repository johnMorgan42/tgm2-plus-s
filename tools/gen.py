"""Turn prog.bin into assembler source that rebuilds to the same bytes.
usage: gen.py prog.bin symbols.txt outdir"""
import sys,os,re
os.environ['PROG_BIN']=sys.argv[1]
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import analyse as A
from analyse import H,L,b,decode
from layout import *
OUT=sys.argv[3]; os.makedirs(OUT,exist_ok=True)
names={};redirect={};hooks={}
for l in open(sys.argv[2]):
    l=l.split('#')[0].split()
    if l and l[0][0]=='@': hooks[int(l[0][1:],16)]=l[1]     # routine replaced on the Saturn
    elif l and l[0][0]=='=': redirect[int(l[0][1:],16)]=l[1]
    elif l: names[int(l[0],16)]=l[1]
HW=[(0x23000000,0x23000008,'HW_IO'),(0x23100000,0x23100008,'HW_SOUND'),(0x24000000,0x24010000,'HW_SPRITES'),
    (0x24040000,0x24045000,'HW_PALETTE'),(0x24050000,0x24050200,'HW_ZOOM'),(0x2405ff00,0x24060000,'HW_VREGS'),(0x24060000,0x24080000,'HW_GFXROM')]
init_end=INIT_RAM+INIT[1]-INIT[0]
done_bits=[]; early_clears=[]; used_refresh=[]; snd_stores=[]
def kind(v):
    if CODE_RAM<=v<CODE_RAM+CODE[1]-CODE[0]: return 'c'
    if INIT_RAM<=v<init_end: return 'd'
    if VARS[0]<=v<=VARS[1]: return 'v'
    if CONST[0]<=v<CEND or PACK[0]<=v<PACK[1]: return 'r'
CEND=CONST[1]
while b[CEND-1]==0: CEND-=1
CEND=(CEND+3)&~3
# whole numbers in the program's literal pools that look like ROM addresses but are not
NOTPTR={0x58000,0x5879f,0x34bc0,0x40000,0x50000,0x70000,0x7ffff,0x80000,0xa0000}
labels=set()            # original addresses that need a label
def name(v):
    k=kind(v)
    return names.get(v) or {'c':'f_%08x','d':'d_%08x','v':'v_%08x','r':'r_%05x'}[k]%v
stats=dict(c=0,d=0,v=0,r=0,hw=0)
def ref(v,count=True):
    """expression for a 32-bit pointer value, or None when it is a plain number"""
    for lo,hi,n in HW:
        if lo<=v<hi: stats['hw']+=count; return n+('+0x%x'%(v-lo) if v>lo else '')
    if v==0x686: stats['c']+=count; return 'boot_soft_reset'
    u=v&0xdfffffff
    k=kind(u)
    if not k or (k=='r' and v==u and v in NOTPTR): return None
    stats[k]+=count
    labels.add(u); return name(u)+('+0x20000000' if v!=u else '')
st=A.analyse()
a2o,o2a=A.a2o,A.o2a
# ---- pass 1: collect pointers
lit_expr={}
for a,k in st.lit.items():
    if k=='l': lit_expr[a]=ref(L(a))
    if k=='l' and L(a) in redirect: lit_expr[a]=redirect[L(a)]
data_expr={}
for s,e in PTRS:
    for o in range(s,e,4):
        if L(o):
            data_expr[o]=ref(L(o)); assert data_expr[o],hex(o)
# code image tail tables point at themselves through literals, handled by labels above
bt={}                   # branch targets
for o,(t,k,X) in st.code.items():
    if k in('b','bs','bc'): bt.setdefault(X,set()).add(o)
for o,(bs,X) in st.tab.items(): bt.setdefault(X,set()).add(bs-4); bt.setdefault(bs,set())
# ---- split into units: no pc-relative reference may cross a boundary
END=CODE[1]
reach=[0]*((END-CODE[0])//2+2)
def link(x,y):
    lo,hi=min(x,y),max(x,y); reach[(lo-CODE[0])//2+1]+=1; reach[(hi-CODE[0])//2+1]-=1
for o,(t,k,X) in st.code.items():
    if X is not None: link(o,X)
    if k in('b','bs','bc','end','call') : link(o,o+2)
for o,(bs,X) in st.tab.items(): link(o,X)
for a,k in st.lit.items():
    if k=='l': link(a,a+2)
cuts=[CODE[0]];acc=0
for i in range(1,(END-CODE[0])//2):
    acc+=reach[i]; o=CODE[0]+i*2
    if acc==0 and o%4==0 and (o in st.func or a2o(o2a(o)) in [ ] or (o2a(o) in labels)) and (o in st.code) and o-cuts[-1]>=64:
        # previous instruction must not fall through
        p=o-2
        if p in st.code and not(st.code.get(p-2,('','',0))[1] in('b','end')): continue
        cuts.append(o)
cuts.append(END)
units=list(zip(cuts,cuts[1:]))
glob=set()
def cname(o):
    a=o2a(o)
    if a in names: return names[a]
    return ('f_%08x' if o in st.func or a in labels else 'l_%08x')%a
def lname(o): return ('t_%08x' if o in st.tab or st.lit.get(o)=='m' else 'n_%08x')%o2a(o)
files=[]
def is_label(o): return o in st.func or o in bt or o2a(o) in labels
callers={}
for a,k in st.lit.items():
    if k=='l' and kind(L(a))=='c': callers.setdefault(L(a),0); callers[L(a)]+=1
for s,e in units:
    fn='code_%08x.s'%o2a(s); files.append(fn)
    out=['! Original address %08x-%08x'%(o2a(s),o2a(e)-1),'\t.include "macros.inc"','\t.section .text.game,"ax"','\t.balign 4']
    o=s; hook_end=None
    while o<e:
        a=o2a(o)
        if o==hook_end: out.append('\t.endif'); hook_end=None
        if is_label(o):
            n=cname(o)
            if n.startswith('l_') : pass
            else: out+=['',"\t.global "+n]
            out.append(n+':')
        if o in st.lit and not (is_label(o) and False): out.append(lname(o)+':')
        if a in hooks:          # same size as what it replaces, so every address stays the same
            n=12 if o%4==0 else 10
            assert all(o+i in st.code and (i==0 or not is_label(o+i)) for i in range(0,n,2)),hex(a)
            out+=['\t.ifdef SATURN','\tmov.l\t9f,r0','\tjmp\t@r0','\tnop']+['\tnop']*(n==12)+['9:\t.long\t'+hooks[a],'\t.else']; hook_end=o+n
        if o in st.code:
            t,k,X=st.code[o]
            pt=st.code.get(o-2,('','',0)); prev_lit=lit_expr.get(pt[2]) if pt[1]=='l' else None
            if k in('b','bs','bc'): out.append('\t%s\t%s'%(t,cname(X)))
            elif k in('l','w','m'):
                c=''
                if k=='l': c='\t! '+(lit_expr[X] or '0x%x'%L(X))
                if k=='w': c='\t! 0x%x'%H(X)
                op,ar=t.format(T=lname(X)).split(' ',1); out.append('\t%s\t%s%s'%(op,ar,c))
            elif prev_lit in('HW_SOUND','HW_IO+0x4') and t.startswith('mov.b r') and ',@r' in t: out.append('\trom_store '+t+'\t! hardware port: reads must keep seeing "ready"')
            elif prev_lit in('HW_SOUND+0x4','HW_SOUND+0x5') and a<0x06030100:
                m=re.match(r'mov\.b r(\d+),@r',t); assert m,(hex(a),t)
                snd_stores.append(a); out.append('\tsnd_store %d, %s, %s'%(96 if prev_lit[-1]=='4' else 112,m[1],t))
            elif t=='mov.b r0,@r11' and 0x0602ad68<=a<0x0602b4e4:     # 'frame done' bit of the video chip, always read back as 0
                done_bits.append(a); out.append('\trom_store '+t)
            elif t=='mov.l r13,@r1' and 0x0602ad68<=a<0x0602b4e4 and prev_lit=='v_06060030' and st.code.get(o+2,('',))[0]=='mov.l @r1,r3':
                # clears 'a refresh has started' just before waiting for the next one. Without it, a frame that took too
                # long is followed at once by the next, so the game catches up instead of losing a refresh
                early_clears.append(a); out.append('\trom_store '+t)
            elif t in ('mov.l r13,@r1','mov.l r13,@r2') and 0x0602ad68<=a<0x0602b4e4 and prev_lit=='v_06060030':
                # the wait is over. The Saturn counts refreshes there, so that two can be due at once
                used_refresh.append(a); out.append('\tused_refresh '+t)
            elif a in ROM_STORES: assert t.startswith('mov.l') and ',@' in t; out.append('\trom_store '+t)
            else: out.append('\t'+t.replace(' ','\t',1))
            o+=2
        elif st.lit.get(o)=='l':
            out.append('\t.long\t'+(lit_expr[o] or '0x%08x'%L(o))); o+=4
        elif o in st.tab: out.append('\t.short\t%s-%s'%(cname(st.tab[o][1]),cname(st.tab[o][0]))); o+=2
        else: out.append('\t.short\t0x%04x'%H(o)); o+=2
    open(OUT+'/'+fn,'w').write('\n'.join(out)+'\n')
# ---- data: raw bytes are taken from prog.bin at build time
assert len(done_bits)==4, done_bits
assert len(early_clears)==8, early_clears
assert len(used_refresh)==8, used_refresh
assert len(snd_stores)==52, len(snd_stores)
MAPS=[L(0x68b58+i*4) for i in range(11)]    # background maps: 8-byte header, then 19200 or 38400 bytes the Saturn does not need
MAPS={m:m+8+9600*(4 if L(m)&0x100000 else 2) for m in MAPS}
def data(fn,sect,lo,hi,addr,align=4):
    out=['\t.section %s,"a"'%sect if sect!='.data.game' else '\t.section .data.game,"aw"','\t.balign 4']
    pts=sorted({v for v in labels if addr(lo)<=v<addr(hi)}); off=addr(lo)-lo
    marks=sorted(set([v-off for v in pts])|{o for o in data_expr if lo<=o<hi}|{o+4 for o in data_expr if lo<=o<hi}|{lo,hi})
    marks=[m for m in marks if lo<=m<=hi]
    for m,nx in zip(marks,marks[1:]):
        if m+off in labels: out+=['\t.global '+name(m+off),name(m+off)+':']
        if m in data_expr:
            assert nx==m+4,(hex(m),hex(nx)); out.append('\t.ualong\t'+data_expr[m])
        elif m in MAPS:
            assert nx>=MAPS[m],(hex(m),hex(nx))
            out+=['\t.incbin\t"prog.bin",0x%x,8'%m,'\t.ifndef SATURN','\t.incbin\t"prog.bin",0x%x,0x%x'%(m+8,MAPS[m]-m-8),'\t.endif']
            if nx>MAPS[m]: out.append('\t.incbin\t"prog.bin",0x%x,0x%x'%(MAPS[m],nx-MAPS[m]))
        else: out.append('\t.incbin\t"prog.bin",0x%x,0x%x'%(m,nx-m))
    open(OUT+'/'+fn,'w').write('\n'.join(out)+'\n')
data('data_init.s','.data.game',INIT[0],CONST[0],lambda o:o-INIT[0]+INIT_RAM)
data('data_const.s','.rodata.const',CONST[0],CEND,lambda o:o)
data('data_pack.s','.rodata.pack',PACK[0],PACK[1],lambda o:o)
# ---- start-up code (arcade only) runs in place at address 0
A.CS,A.CE=0x400,0x780
A.CODE_END=0x780
bs=A.T(); bs.code={};bs.lit={};bs.pool=set();bs.func=set();bs.tab={}
assert A.trace([0x400,0x658,0x674,0x67a,0x680,0x686,0x6ac,0x6dc,0x710],bs)
LT={0x313fc:'link_vars',0x31400:'link_vars_end',0x31404:'link_code_rom',0x31408:'link_code_ram',0x3140c:'link_code_size',0x31410:'link_data_rom',0x31414:'link_data_ram',0x31418:'link_data_size'}
out=['! Arcade start-up: vectors, RAM tests, copy to RAM. Not used on the Saturn.','\t.section .boot,"ax"','\t.global boot_reset,boot_soft_reset']
bl={X for t,k,X in bs.code.values() if k in('b','bc','bs')}|{L(i) for i in range(0,0x80,4) if 0x400<=L(i)<0x780}|{0x686}
bn=lambda o:{0x400:'boot_reset',0x686:'boot_soft_reset'}.get(o,'b_%03x'%o)
o=0
while o<0x780:
    if o in bl: out.append(bn(o)+':')
    if o in bs.lit: out.append('bn_%03x:'%o)
    if o in bs.code:
        t,k,X=bs.code[o]
        if k in('b','bs','bc'): t+=' '+bn(X)
        elif k in('l','w','m'): t=t.format(T='bn_%03x'%X)
        out.append('\t'+t); o+=2
    elif o<0x400 or (bs.lit.get(o)=='l' or o>=0x720 and o%4==0):
        v=L(o)
        e=LT.get(v) or (bn(v) if o<0x80 and v in bl else None) or ('__stack' if v==STACK else None) or (ref(v,False) if v>=0x06000000 and v<0x07000000 else None) or '0x%08x'%v
        out.append('\t.long\t'+e); o+=4
    else: out.append('\t.short\t0x%04x'%H(o)); o+=2
out+=['','\t.section .linktab,"a"']+sum([['\t.global '+n,n+':','\t.long\t'+x] for (a,n),x in zip(sorted(LT.items()),['__vars_start','__vars_end','__code_rom','__code_start','__code_size','__data_rom','__data_start','__data_size'])],[])
open(OUT+'/boot.s','w').write('\n'.join(out)+'\n')
# ---- variables
out=['\t.section .bss.game,"aw",@nobits','\t.balign 4']
vs=sorted({v for v in labels if kind(v)=='v'}|{VARS[0],VARS[1]})
for v,n in zip(vs,vs[1:]+[None]):
    out+=['\t.global '+name(v),name(v)+':']
    if n: out.append('\t.space\t0x%x'%(n-v))
open(OUT+'/vars.s','w').write('\n'.join(out)+'\n')
open(OUT+'/files.ld','w').write('\n'.join('*%s(.text.game)'%f.replace('.s','.o') for f in files)+'\n')
open(OUT+'/files.mk','w').write('CODE_OBJS := '+' '.join('$(B)/'+f.replace('.s','.o') for f in files)+'\n')
print('units %d (largest %d bytes), routines %d, labels %d'%(len(units),max(e-s for s,e in units),len({o for o in st.func}|{a2o(v) for v in labels if kind(v)=='c' and a2o(v) in st.code}),len(labels)))
print('pointer words: code literals %d, data tables %d; targets %s'%(sum(1 for x in lit_expr.values() if x),len(data_expr),stats))
