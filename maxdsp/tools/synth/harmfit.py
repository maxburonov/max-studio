# Harmonic richness independent of the octave a sound plays in: energy in octave bands counted from the strongest low partial.
# usage: harmfit.py <label>=<glob> ...   (median over files; dB re total). For basses, where presets differ in octave convention.
import sys,glob,os,numpy as np
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from mixfit import load
def prof(fn):
    L,R,sr=load(fn); M=0.5*(L+R); n=1<<15; acc=np.zeros(n//2+1); k=0
    for i in range(0,len(M)-n,n//2):
        s=M[i:i+n]
        if np.sqrt((s**2).mean())<10**(-45/20): continue      # silence and tails are left out
        acc+=np.abs(np.fft.rfft(s*np.hanning(n)))**2; k+=1
    if k==0: return None
    fr=np.fft.rfftfreq(n,1/sr); lowm=(fr>25)&(fr<400); f0=fr[lowm][np.argmax(acc[lowm])]; tot=acc[fr>20].sum()
    return [f0]+[10*np.log10(acc[(fr>=f0*a*0.71)&(fr<f0*b*0.71)].sum()/tot+1e-12) for a,b in ((1,2),(2,4),(4,8),(8,16),(16,32),(32,64),(64,1e9))]
names=['strongest low Hz','x1','x2','x4','x8','x16','x32','x64+']
rows={}
for a in sys.argv[1:]:
    lab,g=a.split('=',1); P=[p for p in (prof(f) for f in sorted(glob.glob(g))) if p]
    if P: rows[lab]=(len(P),np.median(np.array(P),axis=0))
print(f'{"":18s}'+''.join(f'{l[:12]:>12s}' for l in rows)); print(f'{"files":18s}'+''.join(f'{v[0]:12d}' for v in rows.values()))
for i,nm in enumerate(names): print(f'{nm:18s}'+''.join(f'{v[1][i]:12.1f}' for v in rows.values()))
