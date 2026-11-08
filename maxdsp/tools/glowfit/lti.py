import numpy as np, sys
from opt import data, run, names
from null import db
p=[float(a) for a in sys.argv[1].split(',')]
for (x,d,sr),n in zip(data,names):
    o=run(x,sr,p)[:len(d)]
    r=(d[:,0]-o[:,0]).astype(np.float64); xs=x[:,0].astype(np.float64)
    # least-squares FIR (256 taps, centred) from the dry input to the residual: what a fixed EQ could still remove
    L=256; c=64
    X=np.lib.stride_tricks.sliding_window_view(np.pad(xs,(L-c,c)),L)[:len(xs)][:, ::-1]
    sub=slice(0,len(xs),7)
    h,*_=np.linalg.lstsq(X[sub],r[sub],rcond=None)
    r2=r-X@h
    print(f"{n}: residual {db(r)-db(d[:,0]):.1f} dB -> after a fixed EQ {db(r2)-db(d[:,0]):.1f} dB")
