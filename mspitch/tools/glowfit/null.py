import numpy as np, subprocess, sys
from scipy.io import wavfile
P="/mnt/user-data/uploads/Max Studio/Plugin Lab/"
def rd(f):
    sr,x=wavfile.read(P+f); return sr,x.astype(np.float32)
def ours(x,sr,p):
    out=subprocess.run(["./glowraw",str(sr)]+[str(v) for v in p],input=np.ascontiguousarray(x).tobytes(),capture_output=True).stdout
    return np.frombuffer(out,dtype=np.float32).reshape(-1,2)
def db(a): return 10*np.log10(np.mean(a**2)+1e-20)
def align(ref,y):
    # Dopamine has a fixed latency: find it on the left channel
    n=min(len(ref),48000*4); best=0;bv=-1
    for lag in range(0,200):
        v=np.dot(ref[lag:lag+n,0],y[:n,0])
        if v>bv: bv=v;best=lag
    return best
def test(name,p,show=True):
    sr,x=rd("_signals/"+name); _,d=rd("Gem_Dopamine/"+(__import__("os").environ.get("SET","default"))+"/"+name)
    lag=32   # measured: every signal, by full cross-correlation
    d=d[lag:lag+len(x)]; o=ours(x,sr,p)[:len(d)]; x=x[:len(d)]
    res=db(d-o)-db(d); eff=db(d-o)-db(d-x)
    if show: print(f"{name}: lag {lag}, null residual {res:.1f} dB under the Dopamine render; of its effect left {eff:.1f} dB (effect itself {db(d-x)-db(d):.1f} dB)")
    return res,eff
if __name__=="__main__":
    p=[float(a) for a in sys.argv[1:]]
    for n in ["voice.wav","levels.wav","sweep.wav"]: test(n,p)
