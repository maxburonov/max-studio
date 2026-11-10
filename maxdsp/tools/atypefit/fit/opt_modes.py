# the other modes, SC filter, Compress: fitted on their own settings (measured at the default Amount only)
import os; os.environ['ATLIB']=os.environ.get('ATLIB','/tmp/claude-0/at/libatype5.so')
import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
from scipy.optimize import least_squares
T=np.load(sys.argv[1]).astype(np.float32); ft=np.load(sys.argv[2]); ft=np.r_[ft[:18],np.zeros(20)] if len(ft)<38 else ft
AKs=np.array([0,0.25,0.5,0.75,1.0])
SIGS=('levels','sweep','voice'); DEC=96
def rr(s): return {n:ref(s,n)[::DEC] for n in SIGS}
def resid_for(S, apply):
    refs={s:rr(s) for s in S}
    def res(v):
        q,f=apply(v); r=[]
        for s in S:
            d=setting(s); d['link']='Off' if s=='SC_Link_-_Off' else 'On'
            for n in SIGS:
                y=render(sig(n),knobs(d),f,q)[::DEC]; yr=refs[s][n]
                r.append(((y-yr)/(np.sqrt((yr**2).mean())+1e-6)).ravel()/np.sqrt(len(y)))
        return np.concatenate(r)
    return res
# modes: one row at Amount 29 % (rows for other amounts scaled by Amount / 0.29), per-band levels for the mode
MOD=[(1,'Expand'),(2,'Air'),(3,'Crush'),(4,'Gated')]
if len(sys.argv)>3: MOD=[x for x in MOD if x[1] in sys.argv[3].split(',')]
for m,name in MOD:
    S=['Mode_-_'+name]
    def apply(v,m=m):
        q=T.copy(); row=v[:31]
        for a in range(5): q[m][a]=row*(AKs[a]/0.29)
        f=ft.copy(); f[18+4*m:18+4*m+4]=v[31:35]
        if m==4: f[14]=v[35]; f[16]=max(0.1,v[36])
        return q,f
    v0=np.r_[T[0][1]*1.0, [0,0,0,0]] if m!=4 else np.r_[T[0][1]*1.0,[0,0,0,0],-40.0,5.0]
    if m==2: v0[31:33]=-60
    if m>=3: v0[:31]=np.interp(EK,[-72,-24,-18,-12,-6,0,18],[3.9,3.9,3.4,0.2,-4.3,-9.1,-25])
    fit=least_squares(resid_for(S,apply),v0,max_nfev=25,diff_step=0.02)
    q,f=apply(fit.x); T=q; ft=f
    print(name,'cost',round(fit.cost,4),'band dB',np.round(fit.x[31:35],1),flush=True)
# Compress (Excite): the reduction scale; SC filter Cut / Tilt: their filter
for S,idx,v0 in ([] if len(sys.argv)>3 else [(['SC_Filt_-_Cut_On'],[11],[200.0]),(['SC_Filt_-_Tilt_On'],[12,13],[3.0,1000.0])]):
    def apply(v,idx=idx):
        f=ft.copy(); f[idx]=v; return T,f
    fit=least_squares(resid_for(S,apply),v0,max_nfev=30,diff_step=0.02)
    ft[idx]=fit.x; print(S[0],np.round(fit.x,3),'cost',round(fit.cost,4),flush=True)
np.save(os.environ.get('OUTT','/tmp/claude-0/at/T2.npy'),T); np.save(os.environ.get('OUTF','/tmp/claude-0/at/ft2.npy'),ft); print('saved')
