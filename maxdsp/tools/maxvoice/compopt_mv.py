# null-test fit of maxdsp::CompModel to one Plugin Lab reference setting: python3 compopt.py <ref folder/setting> <seed> <iters> [start params]
import numpy as np, subprocess, sys
from scipy.io import wavfile
from scipy.signal import fftconvolve
import os
P=os.environ.get("LABP","/mnt/user-data/uploads/Max Studio/Plugin Lab/")
def rd(f): sr,x=wavfile.read(P+f); return sr,x.astype(np.float32)
def db(a): return 10*np.log10(np.mean(np.asarray(a,dtype=np.float64)**2)+1e-20)
ref=sys.argv[1]; names=[n for n in ["voice.wav","levels.wav","attrel.wav","sweep.wav"] if os.path.exists(P+ref+"/"+n)]
data=[]
for n in names:
    sr,x=rd("_signals/"+n); _,d=rd(ref+"/"+n)
    if not data:
        c=fftconvolve(d[:,0],x[::-1,0],mode='full'); lag=int(os.environ.get('LAT', int(np.argmax(np.abs(c))-(len(x)-1)))); print("latency",lag)
    d=d[lag:lag+len(x)]; data.append((x[:len(d)],d,sr))
def run(x,sr,p):
    out=subprocess.run(["./compraw",str(sr)]+[f"{v:.6g}" for v in p],input=np.ascontiguousarray(x).tobytes(),capture_output=True).stdout
    return np.frombuffer(out,dtype=np.float32).reshape(-1,2)
def steps_db(sig,x):
    seg=len(x)//17; return np.array([10*np.log10(np.mean(sig[i*seg+seg//4:(i+1)*seg-seg//4,0]**2)/np.mean(x[i*seg+seg//4:(i+1)*seg-seg//4,0]**2)) for i in range(17)])
LI=names.index('levels.wav');REF=steps_db(data[LI][1],data[LI][0])
def cost(p,show=False):
    tot=0
    for (x,d,sr),n in zip(data,names):
        o=run(x,sr,p)[:len(d)]
        r=db(d[:,0]-o[:,0])-db(d[:,0]); w=2.0 if n=="voice.wav" else 1.0; tot+=w*r
        if n=="levels.wav":
            e=np.sqrt(np.mean((steps_db(o,x)-REF)**2)); tot+=3*e
            if show: print("  level steps rms error %.2f dB" % e, "ours", np.round(steps_db(o,x),1), "ref", np.round(REF,1))
        if show: print(f"  {n}: residual {r:.1f} dB under the reference render (no plugin of ours: {db(d[:,0]-x[:,0])-db(d[:,0]):.1f})")
    return tot
names_p="inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup".split()
p=np.array([0,-20,4,6,5,150,0,0,0,0,0,0.3,0.1,10,0,0,0.0]) if len(sys.argv)<5 else np.array([float(a) for a in sys.argv[4].split(',')])
lo=np.array([-30,-60,1,0,0.05,5,0,0,0,0,0,0,0,1,-6,-6,-20]); hi=np.array([30,0,30,30,100,2000,400,5000,1,50,300,3,3,30,6,6,30])
step=np.array([2,2,0.5,2,1,20,10,100,0.1,2,10,0.1,0.1,1,0.3,0.3,1])
if len(p)>=22:   # (299) with the long-memory stage: memAmount memThr memAtk memRel memMax
    names_p+="memAmount memThr memAtk memRel memMax".split()
    lo=np.r_[lo,[0,-60,100,100,0]]; hi=np.r_[hi,[2,0,20000,20000,12]]; step=np.r_[step,[0.05,1.5,300,300,0.3]]
if len(p)==24:   # (299) and the input-stage saturation: inSat inSatAsym
    names_p+="inSat inSatAsym".split(); lo=np.r_[lo,[0,-1]]; hi=np.r_[hi,[8,1]]; step=np.r_[step,[0.1,0.05]]
rng=np.random.default_rng(int(sys.argv[2])); iters=int(sys.argv[3])
bc=cost(p); print("start",round(bc,2))
for it in range(iters):
    sc=1.0 if it<iters*0.6 else 0.35
    q=np.clip(p+rng.normal(0,1,len(p))*step*sc*(rng.random(len(p))<0.5),lo,hi)
    c=cost(q)
    if c<bc: bc=c;p=q; print(it,round(bc,2),flush=True)
print("best",",".join(f"{v:.4g}" for v in p)); print(dict(zip(names_p,np.round(p,3)))); cost(p,True)
