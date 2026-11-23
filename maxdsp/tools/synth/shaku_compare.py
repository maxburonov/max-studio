# Compares a dry synthdemo note render with a reference shakuhachi wav: harmonic band energies (dB re the fundamental) and the inharmonic share.
# usage: shaku_compare.py ours.wav reference.wav   (the reference audio is NOT part of the repository; only its measurements are used)
import numpy as np, wave, sys
def load(fn,ch=None):
    w=wave.open(fn); n=w.getnchannels(); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)/32768
    if n==2: x=x.reshape(-1,2).mean(1)
    return x,w.getframerate()
def prof(x,sr,a,b,f0):
    s=x[int(a*sr):int(b*sr)]; X=np.abs(np.fft.rfft(s*np.hanning(len(s)))); fr=np.fft.rfftfreq(len(s),1/sr)
    # refine f0 near expected
    m=(fr>f0*.97)&(fr<f0*1.03); f0=fr[m][np.argmax(X[m])]
    v=[]
    for k in range(1,9):
        j=np.argmin(abs(fr-k*f0)); w=max(6,int(k*f0*0.012/(fr[1]-fr[0]))); v.append(np.sqrt((X[j-w:j+w+1]**2).sum()))
    msk=np.ones(len(fr),bool)
    for k in range(1,40): msk&=abs(fr-k*f0)>30
    inh=10*np.log10((X[msk]**2).sum()/(X**2).sum())
    return f0,[round(20*np.log10(a/v[0]),1) for a in v],round(inh,1)
r,sr=load(sys.argv[2]); print('ref ',prof(r,sr,1.2,2.0,411.5)); print('ref2',prof(r,sr,2.5,3.9,411.5))
o,so=load(sys.argv[1]); print('ours',prof(o,so,1.0,3.5,415.3))
