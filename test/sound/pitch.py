# pitch ratio of two recordings of the same music: shift between their average spectra on a logarithmic scale
import numpy as np,wave,sys
def load(f):
    if f.endswith('.wav'):
        w=wave.open(f); return np.frombuffer(w.readframes(w.getnframes()),'<i2').reshape(-1,w.getnchannels()).astype(np.float32).sum(1),w.getframerate()
    return np.fromfile(f,'<i2').reshape(-1,2)[:,0].astype(np.float32),44100
def spec(x,r,a,b):
    x=x[int(a*r):int(b*r)]; n=16384; k=len(x)//(n//2)-1; w=np.hanning(n); s=sum(np.abs(np.fft.rfft(x[i*n//2:i*n//2+n]*w)) for i in range(k)); f=np.geomspace(80,6000,6000); v=np.log(np.interp(f,np.arange(len(s))*r/n,s)+1); 
    return v-np.convolve(np.pad(v,200,'edge'),np.ones(401)/401,'valid')
f1,a1,b1,f2,a2,b2=sys.argv[1:]; A=spec(*load(f1),float(a1),float(b1)); B=spec(*load(f2),float(a2),float(b2)); st=np.log(6000/80)/5999
c=[(float(np.corrcoef(A[max(0,k):6000+min(0,k)],B[max(0,-k):6000-max(0,k)])[0,1]),k) for k in range(-500,501)]
c.sort(reverse=True); 
for v,k in c[:1]+[x for x in c if abs(x[1]-c[0][1])>40][:2]: print('likeness %.3f at ratio first/second %.4f = %.2f semitones'%(v,np.exp(k*st),k*st/np.log(2)*12))
