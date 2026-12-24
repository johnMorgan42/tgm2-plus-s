"""Pick varied screens from captured video memory for the viewer disc.
usage: scenes.py prog.bin out.bin out.ref count name=dump.vram:list.txt:picture.rgb ...
Dumps come from test/sh2run (VRAM=n) or MAME; list and picture from video/ref. out.ref gets the expected pictures."""
import sys,struct,collections,random
import numpy as np
REC=0x10000+0x5000+0x200+0x100
prog=open(sys.argv[1],'rb').read(); L=lambda a:struct.unpack_from('>I',prog,a)[0]
first={}                                     # first tile of every background frame
for i in range(11):
    t=L(0x68b58+i*4); h=L(t); wide=h&0x100000
    m=np.frombuffer(prog,'>u4' if wide else '>u2',9600,t+8).astype(int); m=m&0x7ffff if wide else m+((h>>16&3)<<16)
    m=m.reshape(80,120).T
    for f in range(32): first[tuple(m[f//4*15:f//4*15+15,f%4*20:f%4*20+20:19].ravel())]=(i,f)
want=int(sys.argv[4])*2; pool=[]
for a in sys.argv[5:]:
    n,r=a.split('='); d,l,p=r.split(':'); cur=None
    for x in open(l):
        t=x.split()
        if t[0]=='F': cur=set(); pool.append((n,int(t[1]),d,p,cur))
        elif t[0]=='S':
            X,Y,W,H=int(t[3]),int(t[4]),int(t[9]),int(t[10])
            if X<320 and Y<240 and X+W>0 and Y+H>0: cur.add((t[8],t[14],t[12]))
        elif t[0]=='B': cur.add(('bg',t[5][-2:]!='00' and 0,t[6][4:6]))
        elif t[0]=='L' and t[3]!='post111111ff': cur.add((t[2],t[3]))
random.seed(1); random.shuffle(pool)
seen=set(); picked=[]
for _ in range(min(want,len(pool))):
    b=max(pool,key=lambda s:len(s[4]-seen)+.001*len(s[4]))
    if not b[4]-seen: b=pool[len(picked)*7%len(pool)]
    pool.remove(b); seen|=b[4]; picked.append(b)
out=[]
for n,f,d,p,_ in picked:
    if len(out)==want//2: break
    r=np.fromfile(d,'<u4',REC//4,offset=f*REC); v=r[0x5480+0x38:]; bg=0xFFFFFFFF
    if v[7]&0x8000:
        b=int(v[6]>>24&31); tb=int(r[b*0x200+0x1fc]&255); pg=r[tb*0x200:tb*0x200+512].reshape(16,32)&0x7ffff
        bg=first.get(tuple(int(x) for x in pg[:15,:20:19].ravel()))
        if bg is None: print('no background match',n,f); continue
        bg=bg[0]<<8|bg[1]
    s=r[:0x1800].copy(); vr=r[0x5480:].copy(); vr[0]=bg
    pic=np.fromfile(p,np.uint8,230400,offset=f*230400).copy()
    out.append((bg,n,f,np.concatenate([s,r[0x4000:0x5400],r[0x5400:0x5480],vr]).astype('>u4').tobytes(),pic.tobytes()))
out.sort(key=lambda x:(x[0]&0xffffff00,x[1],x[2]))
open(sys.argv[2],'wb').write(b''.join(o[3] for o in out)); open(sys.argv[3],'wb').write(b''.join(o[4] for o in out))
open(sys.argv[3]+'.txt','w').write(''.join('%s %d %08x\n'%(o[1],o[2],o[0]) for o in out))
print(len(out),'scenes')
