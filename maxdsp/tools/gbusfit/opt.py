import os, sys
import sys; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from fit import *
from scipy.optimize import minimize
from concurrent.futures import ThreadPoolExecutor
NAMES_F="detOffset asym logDet floorDb a0 a1 a2 a3 a4 a5 r0 r1 r2 r3 autoFast autoSlowAtk autoSlow autoMix".split()+[f"s{r}_{i}" for r in range(3) for i in range(8)]+"t0 t1 t2".split()+[f"g{i}" for i in range(6)]+["grRel"]
P0=np.array([21.5,0.2, 0.05,0.25,1.0,2.5,8.0,25.0, 60,90,200,330, 60,500,5000,0.4]+[0,.15,.35,.45,.5,.55,.6,.65, 0,.3,.65,.75,.75,.78,.8,.8, 0,.4,.85,.9,.9,.9,.9,.9]+[-16,-6,-2.5, 0.05,15])
LOGP={i for i,n in enumerate(NAMES_F) if n not in ('detOffset','asym','logDet','floorDb','autoMix','t0','t1','t2') and not n.startswith('s')}
def full(p,free,sub):
    q=P0.copy(); q[free]=sub; return q
def enc(v,idx): return np.array([np.log(v[j]) if i in LOGP else v[j] for j,i in enumerate(idx)])
def dec(u,idx): return np.array([np.exp(u[j]) if i in LOGP else u[j] for j,i in enumerate(idx)])
pool=ThreadPoolExecutor(2)
def cost(q,sets,sigs=('attrel','levels'),show=False):
    jobs=[(n,s) for n in sets for s in sigs]
    r=list(pool.map(lambda j: resid(j[0],j[1],q)[0], jobs))
    if show:
        for (n,s),v in zip(jobs,r): print(f"   {n[:55]:55s} {s:7s} {v:6.1f} dB")
    return float(np.mean(r))
def fitstage(free,sets,iters=300,sigs=('attrel','levels')):
    global P0
    idx=[NAMES_F.index(f) for f in free]
    u0=enc(P0[idx],idx)
    f=lambda u: cost(full(None,idx,dec(u,idx)),sets,sigs)
    print('start',round(f(u0),2),flush=True)
    res=minimize(f,u0,method='Nelder-Mead',options=dict(maxfev=iters,xatol=1e-3,fatol=1e-3,initial_simplex=None))
    P0=full(None,idx,dec(res.x,idx)); print('end',round(res.fun,2), dict(zip(free,np.round(P0[idx],4))),flush=True)
    np.save('/tmp/claude-0/ssl/P0.npy',P0)
    return res.fun
