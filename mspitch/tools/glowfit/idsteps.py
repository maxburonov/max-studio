# steps.wav analysis: gain and phase of the reference at each frequency and level (settled last 100 ms of each 250 ms step)
import numpy as np, sys
from scipy.io import wavfile
P="/mnt/user-data/uploads/Max Studio/Plugin Lab/Gem_Dopamine/"
sr=48000; F=[40,80,150,300,600,1000,2000,3000,4500,6500,9000,12000,16000]; L=list(range(-60,1,6)); seg=int(.25*sr)
def load(folder, lag=32):
    y=wavfile.read(P+folder+"/x_steps.wav")[1][:,0].astype(np.float64); return y[lag:]
def table(y):
    x=wavfile.read("/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/extra/steps.wav")[1][:,0].astype(np.float64)
    pos=int(.2*sr); G=np.zeros((len(F),len(L)),complex)
    for i,f in enumerate(F):
        for j,l in enumerate(L):
            a=pos+j*seg+seg-int(.1*sr); b=pos+(j+1)*seg
            t=np.arange(a,b); e=np.exp(-2j*np.pi*f*t/sr)
            G[i,j]=np.sum(y[a:b]*e)/np.sum(x[a:b]*e)
        pos+=len(L)*seg+int(.1*sr)
    return G
if __name__=="__main__":
    G=table(load(sys.argv[1] if len(sys.argv)>1 else "default"))
    print("f\\L  "+" ".join(f"{l:>6}" for l in L))
    for i,f in enumerate(F): print(f"{f:5d} "+" ".join(f"{20*np.log10(abs(g)):6.2f}" for g in G[i]))
    print("phase deg")
    for i,f in enumerate(F): print(f"{f:5d} "+" ".join(f"{np.degrees(np.angle(g)):6.1f}" for g in G[i]))
