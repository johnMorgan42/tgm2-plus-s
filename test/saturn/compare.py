"""compare.py film.mkv|folder-of-ppm expected.ref scenes.txt out.png : match the viewer disc's film with the expected pictures"""
import sys,os,subprocess
import numpy as np
from PIL import Image
if os.path.isdir(sys.argv[1]): raw=b''.join(open(sys.argv[1]+'/'+n,'rb').read()[-230400:] for n in sorted(os.listdir(sys.argv[1])) if n[-4:]=='.ppm')
else: raw=subprocess.run(['ffmpeg','-v','error','-i',sys.argv[1],'-f','rawvideo','-pix_fmt','rgb24','-'],stdout=subprocess.PIPE).stdout
v=np.frombuffer(raw,np.uint8).reshape(-1,240,320,3)
ref=np.fromfile(sys.argv[2],np.uint8).reshape(-1,240,320,3); names=[l.split() for l in open(sys.argv[3])]
# one shown screen = a run of equal pictures of 6 or more, separated by black
lit=v.reshape(len(v),-1)[:, ::97].max(1)>0
same=np.r_[False,[bool(lit[i]) and np.array_equal(v[i],v[i-1]) for i in range(1,len(v))]]
runs=[];i=0
while i<len(v):
    if not lit[i]: i+=1; continue
    j=i
    while j<len(v) and lit[j]: j+=1
    if j-i>=6: runs.append(v[(i+j)//2])
    i=j
print(len(runs),'screens filmed,',len(ref),'expected')
res=[]
for b,p in enumerate(runs[-len(ref):] if len(runs)>=len(ref) else []):      # an extra first one is the loading text
    if b==0: shift=min((-2,-1,0,1,2),key=lambda k:np.abs(np.roll(p,k,1).astype(int)-ref[b]).sum()); print('film shifted by',shift)
    p=np.roll(p,shift,1); p[:,319 if shift<0 else 0]=ref[b][:,319 if shift<0 else 0]     # Mednafen's window starts a dot off
    d=np.abs(p.astype(int)-ref[b]).max(2); res.append((b,int((d>24).sum()),float(np.sqrt((np.square(p.astype(float)-ref[b])).mean())),p))
got={r[0]:r for r in res}
print('missing',[ (i,*names[i]) for i in range(len(ref)) if i not in got][:20])
res=sorted(got.values(),key=lambda r:-r[1])
print('dots off by more than 24 of 255: median %d, worst:'%np.median([r[1] for r in res]))
for r in res[:14]: print('  scene',r[0],*names[r[0]],'dots',r[1],'rms %.1f'%r[2])
rows=[np.concatenate([ref[r[0]],r[3],np.repeat(np.minimum(np.abs(r[3].astype(int)-ref[r[0]]).max(2)*4,255).astype(np.uint8)[:,:,None],3,2)],1) for r in res[:int(sys.argv[5]) if len(sys.argv)>5 else 4]]
if rows: Image.fromarray(np.concatenate(rows)).save(sys.argv[4])
