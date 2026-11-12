#!/usr/bin/env python3
# (308) per-band log-spectral distance of stretch renders vs the reference (local +-60 ms alignment). usage: warp_bands.py RATIO FILE...  (reference path inside)
import sys; sys.path.insert(0,'/home/claude/max-studio/maxdsp/tools')
import warp_measure as w, numpy as np
U='/mnt/user-data/uploads/Music/'
ratio=float(sys.argv[1])
sr,ref=w.load(U+'warp_R0_original_warpoff.wav'); r0,_=w.sounding(ref,sr)
tr,Lr=w.logspec(ref,sr); live=Lr.max(axis=0)>Lr.max()-50
groups={'low':(0,11),'lmid':(11,22),'hmid':(22,31),'high':(31,40)}
for p in sys.argv[2:]:
    _,x=w.load(p); a0,_=w.sounding(x,sr); tx,Lx=w.logspec(x,sr)
    centre=np.clip(np.searchsorted(tr, r0/sr+(tx-a0/sr)/ratio),0,len(tr)-1)
    Rn=Lr-Lr.mean(axis=0); Xn=Lx-Lx.mean(axis=0)
    acc=[]
    for j in range(len(tx)):
        c=centre[j]
        if not live[c]: continue
        lo,hi=max(0,c-6),min(len(tr),c+7)
        D=np.abs(Xn[:,j:j+1]-Rn[:,lo:hi]); k=np.argmin(D.mean(axis=0)); acc.append(D[:,k])
    A=np.array(acc)
    print(f"{p.split('/')[-1]:34s}", ' '.join(f"{g} {A[:,a:b].mean():.2f}" for g,(a,b) in groups.items()), f"all {A.mean():.2f}")
