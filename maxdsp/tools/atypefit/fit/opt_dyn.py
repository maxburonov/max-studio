import os, sys; os.environ['ATLIB']=os.environ.get('ATLIB','/tmp/claude-0/at/libatype5.so'); sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
from scipy.optimize import minimize
T=np.load(os.environ['INT']); ft=np.load(os.environ['INF'])
S=['default','Atk_Knee_-_-10.0','Atk_Knee_-_10.0','Release_-_-10.0','Release_-_10.0','Amount_-_50_%','Amount_-_100_%','Amount_-_75_%']
idx=[4,5,6,7,8,9,10]+([38] if os.environ.get('LA') else [])
def f(v):
    q=ft.copy(); q[idx]=v
    if q[4]<=0.01 or q[6]<=1 or q[9]<0 or q[10]<0 or (len(q)>38 and (q[38]<0 or q[38]>20)): return 50
    tot=[null(s,n,q,T)[0] for s in S for n in ('attrel','voice','levels')]
    return float(np.mean(tot))
v0=ft[idx]
print('start',f(v0))
r=minimize(f,v0,method='Powell',options={'maxfev':int(sys.argv[1]) if len(sys.argv)>1 else 250,'xtol':1e-3,'ftol':1e-3})
ft[idx]=r.x; np.save(os.environ['OUTF'],ft)
print('end',r.fun, dict(zip([FTN[i] for i in idx],np.round(r.x,4))))
