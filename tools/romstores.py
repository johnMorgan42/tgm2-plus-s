"""List store instructions whose address register was loaded with a pointer to read-only data."""
import sys,os,re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import analyse as A; from analyse import L
st=A.analyse(); isrom=lambda v:0x36304<=(v&0xdfffffff)<0xad2c8 and v not in(0x40000,0x50000,0x58000,0x5879f,0x70000,0x7ffff,0x80000,0xa0000)
found={}
for o,(t,k,X) in st.code.items():
    if k!='l' or not isrom(L(X)): continue
    work=[(o+2,frozenset([t.split(',')[1]]))]; seen=set()
    while work:
        p,regs=work.pop()
        while p in st.code and (p,regs) not in seen and len(seen)<4000 and regs:
            seen.add((p,regs)); t2,k2,X2=st.code[p]; op,_,ar=t2.partition(' ')
            def store(q):
                x=st.code[q][0]; m=re.match(r'mov\.[bwl] r\d+,@-?\(?(.*)$',x)
                if m and set(re.findall(r'r\d+',m.group(1)))&regs: found.setdefault(q,set()).add(L(X)&0xdfffffff)
            store(p)
            if k2 in('b','bs','call','end') or op.endswith('/s'): store(p+2)     # delay slot
            # effects
            d=ar.split(',')[-1] if ar and '@' not in ar.split(',')[-1] else None
            if d and re.fullmatch(r'r\d+',d):
                if op=='mov' and ar.split(',')[0] in regs: regs=regs|{d}
                elif op=='add': 
                    if ar.split(',')[0] in regs: regs=regs|{d}
                elif op.startswith('cmp') or op=='tst': pass
                else: regs=regs-{d}
            if k2 in('b','bc'): 
                work.append((X2,regs))
                if k2=='b': break
            if k2=='call': regs=regs-{'r0','r1','r2','r3','r4','r5','r6','r7'}
            if k2=='bs': regs=regs-{'r0','r1','r2','r3','r4','r5','r6','r7'}
            if k2=='end': break
            p+=2
for p in sorted(found): print('%05x %08x %-24s %s'%(p-0x780,A.o2a(p),st.code[p][0],' '.join('%x'%v for v in sorted(found[p]))))
