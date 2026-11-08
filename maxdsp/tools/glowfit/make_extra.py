# Identification signals for the Plugin Lab "extra" option (48 kHz, float32, both channels the same).
# Each file starts with 0.2 s of silence; positions are fixed so the analysis can cut them (see the comments).
import numpy as np, sys
from scipy.io import wavfile
sr=48000; out=sys.argv[1] if len(sys.argv)>1 else "."
def tone(f,db,n,ph=0.0): t=np.arange(n)/sr; return 10**(db/20)*np.sin(2*np.pi*f*t+ph)
def fade(x,ms=3):
    k=int(sr*ms/1000); w=np.ones(len(x)); w[:k]=np.linspace(0,1,k); w[-k:]=np.linspace(1,0,k); return x*w
def save(name,x):
    x=np.concatenate([np.zeros(int(0.2*sr)),x]).astype(np.float32); wavfile.write(f"{out}/{name}",sr,np.stack([x,x],1))
# 1) steps: 13 frequencies x 11 levels (-60..0 dB in 6 dB steps), 250 ms each, continuous within a frequency, 100 ms gap
F=[40,80,150,300,600,1000,2000,3000,4500,6500,9000,12000,16000]; L=list(range(-60,1,6)); seg=int(0.25*sr)
parts=[]
for f in F:
    ph=0.0; blk=[]
    for l in L:
        blk.append(10**(l/20)*np.sin(2*np.pi*f*np.arange(seg)/sr+ph)); ph+=2*np.pi*f*seg/sr
    parts.append(fade(np.concatenate(blk))); parts.append(np.zeros(int(0.1*sr)))
save("steps.wav",np.concatenate(parts))
# 2) level sweeps: 20 Hz .. 20 kHz log, 3 s, at -60 -45 -30 -18 -6 dB, 0.3 s gaps
T=3.0; n=int(T*sr); t=np.arange(n)/sr; K=T/np.log(1000); sw=np.sin(2*np.pi*20*K*(np.exp(t/K)-1))
save("lsweeps.wav",np.concatenate([np.concatenate([fade(10**(l/20)*sw,10),np.zeros(int(0.3*sr))]) for l in [-60,-45,-30,-18,-6]]))
# 3) bursts: at 100 / 1k / 5k / 12k Hz: 0.4 s at -50, 0.2 s at -10, 0.6 s at -50 (continuous phase), 0.1 s gap
parts=[]
for f in [100,1000,5000,12000]:
    a=np.concatenate([np.full(int(.4*sr),-50.0),np.full(int(.2*sr),-10.0),np.full(int(.6*sr),-50.0)])
    x=10**(a/20)*np.sin(2*np.pi*f*np.arange(len(a))/sr); parts+= [fade(x),np.zeros(int(.1*sr))]
save("bursts.wav",np.concatenate(parts))
# 4) pink noise at -42, -27, -12 dB RMS, 2 s each, 0.2 s gaps (seed 7)
rng=np.random.default_rng(7); N=int(2*sr); w=rng.standard_normal(N); W=np.fft.rfft(w); fr=np.fft.rfftfreq(N,1/sr); W[1:]/=np.sqrt(fr[1:]); W[0]=0; p=np.fft.irfft(W,N); p/=np.sqrt(np.mean(p**2))
save("pink.wav",np.concatenate([np.concatenate([fade(10**(l/20)*p,10),np.zeros(int(.2*sr))]) for l in [-42,-27,-12]]))
# 5) two tones: a quiet 1 kHz probe (-50 dB) with a loud tone (-12 dB) at 100 Hz, 5 kHz, 12 kHz; then the probe alone; 1 s each
parts=[]
for m in [100,5000,12000,None]:
    x=tone(1000,-50,sr)+(tone(m,-12,sr) if m else 0); parts+=[fade(x),np.zeros(int(.1*sr))]
save("twotone.wav",np.concatenate(parts))
