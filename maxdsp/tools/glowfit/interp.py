import numpy as np, re
from null import rd, db
from opt import run
def best(f): return np.array([float(v) for v in open(f).read().split("best ")[1].split("\n")[0].replace(" ","").split(",")])
anch={0.0:best("st2_Compression_-_0.00.log"),0.25:best("st2_Compression_-_0.25.log"),0.4:best("st2_default.log"),0.75:best("st2_Compression_-_0.75.log"),1.0:best("st2_Compression_-_1.00.log")}
LOG={8,9,10,13,14,30,31,32,33}   # Hz and ms: interpolate in log
def at(c):
    ks=sorted(anch); 
    for a,b in zip(ks,ks[1:]):
        if a<=c<=b:
            t=(c-a)/(b-a); pa,pb=anch[a],anch[b]; out=pa.copy()
            for i in range(len(pa)):
                out[i]=np.exp(np.log(pa[i])*(1-t)+np.log(pb[i])*t) if (i in LOG and pa[i]>0 and pb[i]>0) else pa[i]*(1-t)+pb[i]*t
            return out
def steps(sig,x):
    seg=len(x)//17; return np.array([10*np.log10(np.mean(sig[i*seg+seg//4:(i+1)*seg-seg//4]**2)/np.mean(x[i*seg+seg//4:(i+1)*seg-seg//4]**2)) for i in range(17)])
print("Compression | vocal null | levels null | level-step rms error")
for c in [0.0,0.1,0.2,0.25,0.3,0.4,0.5,0.6,0.7,0.75,0.8,0.9,1.0]:
    st="default" if c==0.4 else f"Compression_-_{c:.2f}"
    p=at(c); r=[]
    for n in ["voice.wav","levels.wav"]:
        sr,x=rd("_signals/"+n); _,d=rd(f"Gem_Dopamine/{st}/{n}"); d=d[32:32+len(x),0].astype(np.float64)
        o=run(x,sr,p)[:len(d),0].astype(np.float64); r.append(db(d-o)-db(d))
        if n=="levels.wav": e=np.sqrt(np.mean((steps(o,x[:,0])-steps(d,x[:,0]))**2))
    print(f"{c:.2f} | {r[0]:.1f} | {r[1]:.1f} | {e:.2f}", flush=True)
