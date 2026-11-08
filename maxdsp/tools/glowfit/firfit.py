import numpy as np, sys, os
from null import rd, db
from opt import run
# least-squares FIR after our model (L taps, `pre` of them before the current sample = latency we would add)
def design(states, p, L=256, pre=32):
    rows=[]; tgt=[]
    for st in states:
        for n in ["voice.wav","sweep.wav","levels.wav","attrel.wav"]:
            sr,x=rd("_signals/"+n); _,d=rd(f"Gem_Dopamine/{st}/{n}"); d=d[32:32+len(x),0].astype(np.float64)
            o=run(x,sr,p)[:len(d),0].astype(np.float64)
            op=np.pad(o,(L-pre,pre))
            X=np.lib.stride_tricks.sliding_window_view(op,L)[:len(o)][:, ::-1]
            sub=slice(0,len(o),5); rows.append(X[sub]); tgt.append(d[sub])
    A=np.concatenate(rows); b=np.concatenate(tgt)
    h,*_=np.linalg.lstsq(A,b,rcond=None); return h
def check(st,p,h,L=256,pre=32):
    for n in ["voice.wav","sweep.wav","levels.wav","attrel.wav"]:
        sr,x=rd("_signals/"+n); _,d=rd(f"Gem_Dopamine/{st}/{n}"); d=d[32:32+len(x),0].astype(np.float64)
        o=run(x,sr,p)[:len(d),0].astype(np.float64)
        y=np.convolve(np.pad(o,(0,pre)),h)[L-pre-1+0:][:len(o)] if False else None
        op=np.pad(o,(L-pre,pre)); X=np.lib.stride_tricks.sliding_window_view(op,L)[:len(o)][:, ::-1]; y=X@h
        print(f"  {st} {n}: without FIR {db(d-o)-db(d):.1f} dB, with {db(d-y)-db(d):.1f} dB")
if __name__=="__main__":
    st=sys.argv[1]; p=[float(v) for v in sys.argv[2].split(",")]
    h=design([st],p); np.save(f"fir_{st}.npy",h); check(st,p,h)
