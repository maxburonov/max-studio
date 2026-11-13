import numpy as np
from scipy.optimize import least_squares
d=np.load('matchan.npy',allow_pickle=True).item(); fb=d['fb']; ins=d['ins']; T=d['T']; mk=T-ins
ok=(fb>90)&(fb<15000)&np.isfinite(mk).all(0)
LF={1:(221,561,9410),2:(297,545,9410),3:(None,650,9690),4:(297,1362,9410),5:(316,320,7000)}   # learnt low shelf, bell 1, high shelf
SR=48000
def shelf(f,f0,g,hi):  # first-order-ish shelf shape in dB
    r=(f/f0)**2; s=r/(1+r) if hi else 1/(1+r); return g*s
def bell(f,f0,g,q=0.9):
    x=np.log2(f/f0); bw=1/q; return g*np.exp(-0.5*(x/(bw/2.0))**2)
def curve(gs,fr):
    ls,b1,hs=fr; c=np.zeros_like(fb)
    if ls: c+=shelf(fb,ls,gs[0],False)
    c+=bell(fb,b1,gs[1]); c+=shelf(fb,hs,gs[2],True); c+=gs[3]
    return c-np.interp(1000,fb,c)
# 1) how well do 3 bands at the learnt frequencies fit each voice's implied match? (upper bound)
G=[]
for k in range(5):
    r=least_squares(lambda g:(curve(g,LF[k+1])-mk[k])[ok],[0,0,0,0]); G.append(r.x)
    print(f'vocal {k+1}: gains ls {r.x[0]:+.1f} bell1 {r.x[1]:+.1f} hs {r.x[2]:+.1f}  fit rms {np.sqrt(np.mean(r.fun**2)):.2f} dB (implied curve rms {np.sqrt(np.mean(mk[k][ok]**2)):.2f})')
# 2) gains predicted from the voice: g = a * (target - voice) at the band, target from the other voices (leave one out)
def feat(k,Tl):
    ls,b1,hs=LF[k+1]; dif=Tl-ins[k]; dif=dif-np.interp(1000,fb,dif)
    at=lambda f,w:np.mean(dif[(fb>f/2**w)&(fb<f*2**w)])
    return np.array([at(ls,0.5) if ls else 0, at(b1,0.5), at(hs,0.5)])
X=[];Y=[]
for k in range(5):
    Tl=np.nanmean(np.delete(T,k,0),0); X.append(feat(k,Tl)); Y.append(G[k][:3])
X=np.array(X);Y=np.array(Y)
a=np.array([np.sum(X[:,j]*Y[:,j])/np.sum(X[:,j]**2) for j in range(3)]); print('band scale a =',np.round(a,2))
errs=[]
for k in range(5):
    keep=[i for i in range(5) if i!=k]; ak=np.array([np.sum(X[keep,j]*Y[keep,j])/np.sum(X[keep,j]**2) for j in range(3)])
    g=np.r_[ak*X[k],0]; c=curve(g,LF[k+1]); errs.append(np.sqrt(np.mean((c-mk[k])[ok]**2)))
print('leave-one-out rms error of the predicted match curve: %.2f dB (doing nothing %.2f)'%(np.mean(errs),np.mean([np.sqrt(np.mean(mk[k][ok]**2)) for k in range(5)])))
np.save('match_target.npy',dict(fb=fb,T=np.nanmean(T,0),a=a))
