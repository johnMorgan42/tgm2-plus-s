"""clicks.py file.raw|file.wav ... : counts sudden steps in recordings of the sound. Also counts sharp drum hits: compare with a reference."""
import numpy as np,sys,wave
def load(f):
    if f.endswith('.wav'):
        w=wave.open(f); a=np.frombuffer(w.readframes(w.getnframes()),'<i2').reshape(-1,w.getnchannels()); return a.astype(np.float32).sum(1), w.getframerate()
    return np.fromfile(f,'<i2').reshape(-1,2)[:,0].astype(np.float32),44100
def clicks(x):
    # sudden steps: third difference, against its own level in the 20 ms around
    d=np.abs(np.diff(x,3)); n=len(d)//44*44; e=d[:n].reshape(-1,44).max(1)
    pad=np.pad(e,10,'edge'); win=np.lib.stride_tricks.sliding_window_view(pad,21); m=np.median(win,1)
    p=np.sqrt((x[:n].reshape(-1,44)**2).mean(1)); loud=np.convolve(p,np.ones(21)/21,'same')+30
    k=(e>8*m+1)&(e>1.5*loud)&(e==win.max(1)); return np.flatnonzero(k)*.044/44.1*1000/1000, len(x)/44100
for f in sys.argv[1:]:
    x,r=load(f); t,l=clicks(x); print(f, 'rate',r,'peak',abs(x).max(),'clicks',len(t),'in %.0f s'%l, 'per second', np.histogram(t,bins=np.arange(0,l+5,5))[0].tolist())
