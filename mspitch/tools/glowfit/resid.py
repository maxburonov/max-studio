import numpy as np, sys
from opt import data, run, names
from scipy.signal import welch
p=[float(a) for a in sys.argv[1].split(',')]
for (x,d,sr),n in zip(data,names):
    if n not in ("voice.wav","sweep.wav"): continue
    o=run(x,sr,p)[:len(d)]
    f,Pr=welch(d[:,0]-o[:,0],sr,nperseg=4096); _,Pe=welch(d[:,0]-x[:,0],sr,nperseg=4096); _,Pd=welch(d[:,0],sr,nperseg=4096)
    print(n)
    for lo,hi in [(20,80),(80,250),(250,700),(700,2000),(2000,4000),(4000,8000),(8000,14000),(14000,24000)]:
        m=(f>=lo)&(f<hi)
        print(f"  {lo:5d}-{hi:5d} Hz: residual {10*np.log10(Pr[m].sum()/Pd[m].sum()):6.1f} dB, effect {10*np.log10(Pe[m].sum()/Pd[m].sum()):6.1f} dB (of the render there)")
