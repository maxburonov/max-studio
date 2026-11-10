import os, sys; os.environ['ATLIB']='/tmp/claude-0/at/libatype5.so'; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
from scipy.optimize import least_squares
T=np.load('T6.npy'); ft=np.load('ft6.npy')
S=['Amount_-_75_%','Amount_-_100_%','Headroom_-_28dBu','Headroom_-_24dBu','Amount_-_50_%','default']
SIGS=('levels','sweep','voice','attrel'); DEC=96
refs={(s,n):ref(s,n)[::DEC] for s in S for n in SIGS}
rows=[1,2,3,4]
def res(v):
    q=T.copy(); q[0][rows]=v.reshape(len(rows),31); r=[]
    for s in S:
        d=setting(s)
        for n in SIGS:
            y=render(sig(n),knobs(d),ft,q)[::DEC]; yr=refs[(s,n)]
            r.append(((y-yr)/(np.sqrt((yr**2).mean())+1e-6)).ravel()/np.sqrt(len(y)))
    return np.concatenate(r+[np.diff(v.reshape(len(rows),31),2,axis=1).ravel()*0.01])
v0=T[0][rows].ravel().astype(float)
print('start',0.5*(res(v0)**2).sum(),flush=True)
fit=least_squares(res,v0,max_nfev=8,diff_step=0.02,verbose=2)
T[0][rows]=fit.x.reshape(len(rows),31); np.save('T7.npy',T); print('end',fit.cost,flush=True)
