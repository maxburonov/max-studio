import numpy as np, subprocess, sys
from null import rd, db
names=["voice.wav","levels.wav","sweep.wav","attrel.wav"]
data=[]
for n in names:
    sr,x=rd("_signals/"+n); _,d=rd("Gem_Dopamine/default/"+n); d=d[32:32+len(x)]
    data.append((x,d,sr))
def run(x,sr,p):
    out=subprocess.run(["./glowraw",str(sr)]+[f"{v:.6g}" for v in p],input=np.ascontiguousarray(x).tobytes(),capture_output=True).stdout
    return np.frombuffer(out,dtype=np.float32).reshape(-1,2)
def steps_db(sig,x):
    # the change at each 0.4 s level step (the middle half of each step), dB
    seg=len(x)//17; out=[]
    for i in range(17):
        a=i*seg+seg//4; b=(i+1)*seg-seg//4
        out.append(10*np.log10(np.mean(sig[a:b,0]**2)/np.mean(x[a:b,0]**2)))
    return np.array(out)
def bands_db(sig,x,sr):
    # the sweep's change per third octave, 25 Hz .. 20 kHz
    S=np.abs(np.fft.rfft(sig[:,0]))**2; X=np.abs(np.fft.rfft(x[:,0]))**2; f=np.fft.rfftfreq(len(x),1/sr); out=[]
    c=25.0
    while c<20000:
        m=(f>=c/2**(1/6))&(f<c*2**(1/6)); out.append(10*np.log10(S[m].sum()/X[m].sum())); c*=2**(1/3)
    return np.array(out)
REF={}
for (x,d,sr),n in zip(data,names):
    if n=="levels.wav": REF["levels"]=steps_db(d,x)
    if n=="sweep.wav": REF["sweep"]=bands_db(d,x,sr)
def cost(p,show=False):
    tot=0
    for (x,d,sr),n in zip(data,names):
        o=run(x,sr,p)[:len(d)]
        r=db(d[:,0]-o[:,0])-db(d[:,0]-x[:,0])   # the part of Dopamine's effect we miss (dB, under 0 = better than nothing)
        w=2.0 if n=="voice.wav" else 1.0
        tot+=w*r
        if n=="levels.wav":
            e=np.sqrt(np.mean((steps_db(o,x)-REF["levels"])**2)); tot+=3.0*e
            if show: print(f"  level steps: rms error {e:.2f} dB; ours", np.round(steps_db(o,x),2), "ref", np.round(REF["levels"],2))
        if n=="sweep.wav":
            e=np.sqrt(np.mean((bands_db(o,x,sr)-REF["sweep"])**2)); tot+=3.0*e
            if show: print(f"  sweep third-octaves: rms error {e:.2f} dB")
        if show: print(f"  {n}: residual {db(d[:,0]-o[:,0])-db(d[:,0]):.1f} dB under the render; effect left {r:.1f} dB")
    return tot
if __name__=="__main__":
    # lift depth knee air b0 b1 b2 b3 xl xm xa speed warmth attack release outDb
    p=np.array([7.073, -25.08, 14.02, 1.27, 1.079, 1.304, 0.3101, 0.9954, 102.9, 4071, 1.304e+04, 1, 0, 14.99, 92.15, -1.948, 1.087, 0.8699, 0.956, 1.11, -0.1641, 0.6195, -0.6711, 1.092,1.5,-45])
    lo=np.array([2,-60,0.5,0.5,0,0,0,0,30,500,3000,1,0,0.3,10,-3,0.2,0.2,0.2,0.2,-15,-15,-15,-15,0,-90]); hi=np.array([24,-10,16,2.5,3,3,3,3,400,9000,20000,1,0.5,40,600,3,6,6,6,6,15,15,15,15,12,-10])
    step=0.5*np.array([1,2,1,0.15,0.15,0.15,0.15,0.15,10,300,800,0,0,1,10,0.2,0.2,0.2,0.2,0.2,1.5,1.5,1.5,1.5,0.5,3])
    rng=np.random.default_rng(int(sys.argv[1]) if len(sys.argv)>1 else 0)
    bc=cost(p); print("start",bc)
    iters=int(sys.argv[2]) if len(sys.argv)>2 else 300
    for it in range(iters):
        sc=1.0 if it<iters*0.6 else 0.35
        q=np.clip(p+rng.normal(0,1,len(p))*step*sc,lo,hi)
        c=cost(q)
        if c<bc: bc=c;p=q; print(it,round(bc,2),flush=True)
    print("best",", ".join(f"{v:.4g}" for v in p)); cost(p,True)
