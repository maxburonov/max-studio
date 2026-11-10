# static model 2: wet = sum_b g_b G(e_b, A) F_b; G a table over (A, band level e); filters identified from the bands
import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from model import biq, SR, setting
from bandid import fo
from scipy.optimize import least_squares
F=np.load('/tmp/claude-0/at/feat.npy',allow_pickle=True).item()
FQ=np.geomspace(30,18000,60); LV=np.arange(-48,1,3)+0.0
AK=np.array([0,0.25,0.5,0.75,1.0]); EK=np.arange(-72,19,3.0)
def bandsF(d,f,fp):
    r1,r2,r4,q4=fp
    F1=biq('lp',d['xlo'],0.7071,f); F3=biq('hp',d['xmid'],0.7071,f)
    return [F1, 1-F1-F3, F3, biq('hp',d['xhi']*r4,q4,f)]
def Gtab(tab,A,e):
    # tab [len(AK), len(EK)] dB
    i=np.clip(np.searchsorted(AK,A)-1,0,len(AK)-2); t=(A-AK[i])/(AK[i+1]-AK[i])
    row=tab[i]*(1-t)+tab[i+1]*t
    return np.interp(e,EK,row)
def respond(d,f,L,fp,tab,tabC=None):
    Fs=bandsF(d,f,fp); g=[d['glo'],d['glm'],d['ghm'],d['ghi']]; wet=0
    T=tab if (d['ratio']=='Limit' or tabC is None) else tabC
    for b in range(4):
        if np.isneginf(g[b]): continue
        e=L+20*np.log10(np.abs(Fs[b])+1e-12)+(d['hr']-16)
        wet=wet+10**(g[b]/20)*10**(Gtab(T,d['A'],e)/20)*Fs[b]
    return (d['mix']*wet+(1-d['mix']))*10**(d['out']/20)
if __name__=='__main__':
    use=[s for s in F if setting(s)['mode']=='Excite' and setting(s)['scf']=='Off']
    nA,nE=len(AK),len(EK)
    def unpack(v):
        fp=v[:4]; tab=v[4:4+nA*nE].reshape(nA,nE); tabC=v[4+nA*nE:].reshape(nA,nE); return fp,tab,tabC
    def resid(v):
        fp,tab,tabC=unpack(v); r=[]
        for s in use:
            d=setting(s); L,S=F[s]
            r.append((respond(d,1000.0,LV,fp,tab,tabC)-L)/np.maximum(np.abs(L),0.02))
            r.append(0.7*(respond(d,FQ,-12.0,fp,tab,tabC)-S)/np.maximum(np.abs(S),0.02))
        r=np.concatenate(r)
        sm=np.r_[np.diff(tab,2,axis=1).ravel(),np.diff(tabC,2,axis=1).ravel(),3*(tabC-tab)[[0,2,3,4]].ravel()*0.05]*0.15
        return np.r_[r.real,r.imag,sm]
    t0=np.array([[5*a/0.29*0+17.2*a - (17.2*a)*np.clip((e+30)/30,0,3) for e in EK] for a in AK])
    v0=np.r_[1.0,1.0,0.9,0.65,t0.ravel(),t0.ravel()]
    import os
    if os.path.exists("/tmp/claude-0/at/fit2.npy"): v0=np.clip(np.load("/tmp/claude-0/at/fit2.npy"),-79,39); v0[0]=v0[1]=1.0
    lo=np.r_[0.5,0.5,0.6,0.4,[-80]*(2*nA*nE)]; hi=np.r_[2,2,1.5,1.2,[40]*(2*nA*nE)]
    fit=least_squares(resid,v0,bounds=(lo,hi),max_nfev=int(sys.argv[1]) if len(sys.argv)>1 else 60,x_scale=1.0,verbose=0)
    fp,tab,tabC=unpack(fit.x); np.save('/tmp/claude-0/at/fit3.npy',fit.x)
    print('filters',np.round(fp,3),'cost',round(fit.cost,2))
    print('G table (Limit), rows A=',AK,'cols e=',EK[::3])
    for a in range(nA): print('  ',' '.join('%+5.1f'%v for v in tab[a][::3]))
    errs=[]
    for s in use:
        d=setting(s); L,S=F[s]
        e1=20*np.log10(np.abs(respond(d,1000.0,LV,fp,tab,tabC))/np.abs(L)); e2=20*np.log10(np.abs(respond(d,FQ,-12.0,fp,tab,tabC))/np.abs(S))
        errs.append((s,np.abs(e1).max(),np.median(np.abs(e2)),np.abs(e2).max()))
    errs.sort(key=lambda x:-x[1])
    for e in errs[:10]: print('%-24s levels max %.2f dB | sweep median %.2f max %.2f'%e)
    print('all: levels max (median over settings) %.2f, sweep median %.2f, sweep max median %.2f'%(np.median([e[1] for e in errs]),np.median([e[2] for e in errs]),np.median([e[3] for e in errs])))
