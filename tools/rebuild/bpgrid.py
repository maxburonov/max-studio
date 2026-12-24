import numpy as np
SR=22050;OV=30*256;W=43844;HOP=W-OV;OFF=0.13998;sp=60/109
def load(nm):
    d=np.load(f'/tmp/rb/bp_{nm}.npz');k=list(d.keys())
    A={kk:d[kk] for kk in k if d[kk].shape[1]==88}
    n=len(next(iter(A.values())));f=np.arange(n);w=f//142;t=(w*HOP+(f%142+15)*256-OV/2)/SR
    ks=list(A); # Partitioned 2 = onsets, 1 = notes
    ons=[A[x] for x in ks if x.endswith('_2')][0];nt=[A[x] for x in ks if x.endswith('_1')][0]
    if ons.mean()>nt.mean(): ons,nt=nt,ons
    return t,ons,nt
def grid(nm,div=4,nb=464):
    t,o,n=load(nm);b=(t-OFF)/sp*div
    N=nb*div;O=np.zeros((N,88));A=np.zeros((N,88))
    gi=np.round(b).astype(int);ai=np.floor(b+.15).astype(int)
    for i in range(N):
        m=gi==i
        if m.any():O[i]=o[m].max(0)
        m=ai==i
        if m.any():A[i]=n[m].mean(0)
    return O,A
