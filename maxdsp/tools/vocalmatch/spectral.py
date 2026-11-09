# spectrum of a repaired take against its reference (same timing): log-spectral distance on voiced frames and band levels
# python3 spectral.py <dir>   (reference.wav, vocal.wav, repaired.wav)
import numpy as np, sys, wave
def rd(f):
    w=wave.open(f); n=w.getnframes(); ch=w.getnchannels(); sw=w.getsampwidth(); b=w.readframes(n)
    if sw==3:
        a=np.frombuffer(b,np.uint8).reshape(-1,3).astype(np.int32); x=(a[:,0]|(a[:,1]<<8)|(a[:,2]<<16)); x=np.where(x>=1<<23,x-(1<<24),x)/2**23
    else: x=np.frombuffer(b,'<i2')/32768.0
    return x.reshape(-1,ch).mean(1), w.getframerate()
d=sys.argv[1]
r,sr=rd(d+'/reference.wav'); v,_=rd(d+'/vocal.wav'); o,_=rd(d+'/repaired.wav')
n=min(len(r),len(v),len(o)); N=2048; H=512; win=np.hanning(N)
def frames(x): return np.array([np.abs(np.fft.rfft(x[i:i+N]*win))**2 for i in range(0,n-N,H)])
R,V,O=frames(r),frames(v),frames(o)
f=np.fft.rfftfreq(N,1/sr); band=(f>=100)&(f<=12000)
lvl=10*np.log10(R[:,band].sum(1)+1e-20); voiced=lvl>lvl.max()-35
def lsd(A): return np.median(np.sqrt(np.mean((10*np.log10(A[voiced][:,band]+1e-12)-10*np.log10(R[voiced][:,band]+1e-12))**2,1)))
edges=[100,250,500,1000,2000,4000,8000,12000]
def bands(A):
    return [10*np.log10(A[voiced][:,(f>=a)&(f<b)].sum()/R[voiced][:,(f>=a)&(f<b)].sum()) for a,b in zip(edges[:-1],edges[1:])]
# the envelope (timbre, formants): 40 mel bands 100 Hz..12 kHz, independent of where the harmonics sit
mel=lambda h: 2595*np.log10(1+h/700); imel=lambda m: 700*(10**(m/2595)-1)
me=imel(np.linspace(mel(100),mel(12000),41))
def env(A): return np.stack([A[:,(f>=a)&(f<b)].sum(1) for a,b in zip(me[:-1],me[1:])],1)
Re,Ve,Oe=env(R[voiced]),env(V[voiced]),env(O[voiced])
def elsd(A): return np.median(np.sqrt(np.mean((10*np.log10(A+1e-12)-10*np.log10(Re+1e-12))**2,1)))
print(f"  timbre (40 mel bands) distance to the reference: vocal {elsd(Ve):.2f} dB -> repaired {elsd(Oe):.2f} dB")
print(f"  spectrum vs the reference (voiced frames): log-spectral distance vocal {lsd(V):.2f} dB -> repaired {lsd(O):.2f} dB")
print("  band levels repaired - reference (dB): "+'  '.join(f"{a}-{b} {x:+.2f}" for a,b,x in zip(edges[:-1],edges[1:],bands(O))))
Vb=V[voiced]; Ob=O[voiced]
print("  band levels repaired - vocal (dB, the engine's own colour): "+'  '.join(f"{a}-{b} {10*np.log10(Ob[:,(f>=a)&(f<b)].sum()/Vb[:,(f>=a)&(f<b)].sum()):+.2f}" for a,b in zip(edges[:-1],edges[1:])))
print("  band levels vocal - reference (dB):    "+'  '.join(f"{a}-{b} {x:+.2f}" for a,b,x in zip(edges[:-1],edges[1:],bands(V))))
