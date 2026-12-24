"""compare.py runA runB buildA.map-sym buildB : check two traces agree, allowing only moved pointers to differ in variables."""
import sys,struct,subprocess,bisect
def syms(elf):
    t=subprocess.run(['/opt/sh/bin/sh-elf-nm',elf],capture_output=True,text=True).stdout.split('\n')
    return {f[2]:int(f[0],16) for f in map(str.split,t) if len(f)==3}
def secs(elf):
    t=subprocess.run(['/opt/sh/bin/sh-elf-objdump','-h',elf],capture_output=True,text=True).stdout
    return {f[1]:(int(f[3],16),int(f[2],16)) for f in map(str.split,t.split('\n')) if len(f)>5 and f[0].isdigit()}
if __name__=='__main__':
    A,B,ea,eb=sys.argv[1:5]
    sa,sb=syms(ea),syms(eb)
    VS=0x519b4
    xa,xb=secs(ea),secs(eb)
    R=[(xa[k][0],xb[k][0],xa[k][1]) for k in xa if k in xb and k.startswith('.game')]
    R.append((xa['.game_vars'][0]+VS,xb['.game_vars'][0]+VS,1))
    HWR=[]
    for k,n in(('HW_SPRITES',0x10000),('HW_PALETTE',0x5000),('HW_ZOOM',0x200),('HW_VREGS',0x100)): HWR.append((sa[k],sb[k],n))
    def moved(v):
        for a,b,n in HWR:
            if a<=v<a+n: return b+v-a
        m=v&0x20000000;u=v^m
        for a,b,n in R:
            if a<=u<a+n: return (b+u-a)|m
    def lines(p): return open(p).read().split('\n')
    ok=True
    for x in('frames','sound'):
        la,lb=lines(A+'.'+x),lines(B+'.'+x); n=min(len(la),len(lb))
        d=next((i for i in range(n) if la[i]!=lb[i]),None)
        print(x,len(la)-1,len(lb)-1,'same' if d is None and len(la)==len(lb) else 'FIRST DIFFERENCE line %s: %s / %s'%(d,la[d or 0],lb[d or 0])); ok&=d is None and len(la)==len(lb)
    va,vb=open(A+'.vars','rb').read(),open(B+'.vars','rb').read()
    n=min(len(va),len(vb))//4; e='<' if struct.unpack_from('<I',va)[0]==0 or 1 else '>'
    wa,wb=struct.unpack_from('<%dI'%n,va),struct.unpack_from('<%dI'%n,vb)
    bad={};ptr=0
    for i in range(n):
        if wa[i]!=wb[i]:
            if moved(wa[i])==wb[i]: ptr+=1
            elif i%(VS//4)!=0x175bc//4:   # that word is the start-up checksum of the program itself
                 bad.setdefault(i%(VS//4),(i//(VS//4),wa[i],wb[i]))
    print('variables: %d snapshots, %d moved pointers, %d words unexplained'%(n//(VS//4),ptr,len(bad)))
    for k in sorted(bad)[:25]: print('  %08x snap %d: %08x %08x'%(xa['.game_vars'][0]+k*4,*bad[k]))
    print('RESULT','same' if ok and not bad and len(va)==len(vb) else 'DIFFERENT')
