"""inputs.py out frames seed [menu=N] [players=1|2] [service=1] [mash=1] : repeatable pseudo-random controls, 4 bytes a frame"""
import sys,random,struct
o=dict(a.split('=') for a in sys.argv[4:]); N=int(sys.argv[2]); R=random.Random(int(sys.argv[3]))
COIN,TEST,SVC=1,0x20,0x10; START=[1<<24,1<<16]; L,Rt,D,U=[(1<<28)>>8*p for p in(0,1)],[(1<<29)>>8*p for p in(0,1)],[(1<<30)>>8*p for p in(0,1)],[(1<<31)>>8*p for p in(0,1)]
B=[[(1<<27)>>8*p,(1<<26)>>8*p,(1<<25)>>8*p] for p in(0,1)]
menu=int(o.get('menu',0)); two=o.get('players')=='2'; svc=o.get('service')=='1'
hold={}; f=open(sys.argv[1],'wb')
def rnd(p):
    v=0
    for k,w,h in((L,30,14),(Rt,30,14),(D,50,14),(U,3,3),(0,25,3),(1,25,3),(2,15,3)):
        b=B[p][k] if isinstance(k,int) else k[p]
        if hold.get(b,0)>0: hold[b]-=1; v|=b
        elif R.randrange(1000)<w: hold[b]=1+R.randrange(h)
    return v
for t in range(N):
    v=0
    if svc:
        if 400<t<406 or t%9000 in range(8000,8006): v|=TEST
        if t>450:
            k=t%40
            if k<4: v|=D[0] if R.random()<2 and (t//40)%3 else 0
            if 20<=k<24 and (t//40)%3==0: v|=R.Random(t//40).choice([B[0][0],B[0][1],START[0],TEST,L[0],Rt[0],U[0]])if hasattr(R,'Random') else [B[0][0],B[0][1],START[0],TEST,L[0],Rt[0],U[0]][(t//40*7919)%7]
    else:
        if t%120<6 and 600<t and (t<1300 or t%2400<700): v|=COIN
        if 1290<=t<1296 or (t>4000 and t%700<5): v|=START[0]
        if two and t>1500 and t%500<6: v|=START[1]
        if 1330<=t<1330+menu*12 and (t-1330)%12<4: v|=D[0]
        if 1420<=t<1424: v|=B[0][0]
        if t>1480: v|=rnd(0)|(rnd(1) if two else 0)
    f.write(struct.pack('>I',0xffffffff&~v))
