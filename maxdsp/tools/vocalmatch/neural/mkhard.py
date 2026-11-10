# a "produced" version of a test take: reverb (RT60 1.8 s, wet -6 dB) and a quiet chord pad + hats underneath
import numpy as np, wave, sys
from rmvpe_run import rd
from scipy.signal import fftconvolve
x,sr=rd(sys.argv[1]); rng=np.random.default_rng(3)
L=int(2.0*sr); t=np.arange(L)/sr; ir=rng.standard_normal(L)*np.exp(-6.9*t/1.8); ir[:int(0.02*sr)]=0; ir/=np.sqrt((ir**2).sum())
wet=fftconvolve(x,ir)[:len(x)]; y=x+0.5*wet*np.std(x)/max(1e-9,np.std(wet))
n=len(y); tt=np.arange(n)/sr; pad=np.zeros(n)
chords=[[57,60,64],[53,57,60],[55,59,62],[52,55,59]]
for i,ch in enumerate(chords*20):
    a=int(i*2.0*sr); b=min(n,a+int(2.0*sr))
    if a>=n: break
    for m in ch:
        f=440*2**((m-69)/12); ph=(tt[a:b]*f)%1.0; pad[a:b]+=(2*ph-1)*0.33
pad*=0.12*np.std(x)/max(1e-9,np.std(pad))
hats=np.zeros(n)
for k in range(0,n,int(0.25*sr)):
    m=min(n,k+int(0.03*sr)); hats[k:m]+=rng.standard_normal(m-k)*np.exp(-np.arange(m-k)/(0.008*sr))
hats=np.diff(hats,prepend=0)*0.15*np.std(x)/max(1e-9,np.std(hats))
y=y+pad+hats; y*=0.5/np.max(np.abs(y))
w=wave.open(sys.argv[2],'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr); w.writeframes((y*32767).astype('<i2').tobytes()); w.close()
