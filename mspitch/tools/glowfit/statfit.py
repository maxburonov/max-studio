# static (steady sine) fit of a Dolby-A-type structure: y = k * (x + sum_b g_b(e_b) * H_b x), e_b = A*|H_b(f)|
import numpy as np, sys
from scipy.optimize import least_squares
from scipy import signal
from idsteps import table, load, F, L
sr=48000
def biq(kind,f,q):
    if kind=="lp": b,a=signal.iirfilter(2,f,btype="lowpass",ftype="butter",fs=sr) if q is None else rbj("lp",f,q)
    return b,a
def rbj(kind,f,q):
    w=2*np.pi*f/sr; c=np.cos(w); s=np.sin(w); al=s/(2*q)
    if kind=="lp": b=[(1-c)/2,1-c,(1-c)/2]
    elif kind=="hp": b=[(1+c)/2,-(1+c),(1+c)/2]
    a=[1+al,-2*c,1-al]; return np.array(b)/a[0],np.array(a)/a[0]
def resp(ba,f): return signal.freqz(ba[0],ba[1],worN=np.atleast_1d(f),fs=sr)[1]
def bands(p,f):
    # p: f1 q1 f2 q2 f3 q3 f4 q4 ; band1 LP f1, band2 HP f1 * LP f2, band3 HP f3, band4 HP f4
    f1,q1,f2,q2,f3,q3,f4,q4=p
    lp1=resp(rbj("lp",f1,q1),f); hp1=resp(rbj("hp",f1,q1),f); lp2=resp(rbj("lp",f2,q2),f); hp3=resp(rbj("hp",f3,q3),f); hp4=resp(rbj("hp",f4,q4),f)
    import os
    if os.environ.get('COMP','1')=='1': return [lp1, 1-lp1-hp3, hp3, hp4]
    return [lp1, hp1*lp2, hp3, hp4]
def model(P,f,A):
    k=P[0]; fb=P[1:9]; H=bands(fb,f); out=np.ones_like(H[0])
    for b in range(4):
        c,th,pp,r=P[9+4*b:13+4*b]
        e=A*np.abs(H[b]); g=c*(1+(e/th)**pp)**(-r/pp); out=out+g*H[b]
    return k*out
G=table(load(sys.argv[1] if len(sys.argv)>1 else "default"))
ff=np.repeat(np.array(F,float),len(L)); AA=np.tile(10**(np.array(L)/20),len(F)); meas=G.flatten()
def res(P):
    m=np.concatenate([model(P,np.array([f]),np.array([a])) for f,a in zip(ff,AA)]) if False else None
    out=[]
    for i,f in enumerate(F):
        out.append(model(P,np.full(len(L),f),10**(np.array(L)/20)))
    m=np.concatenate(out); d=(m-meas)/np.abs(meas); return np.concatenate([d.real,d.imag])
P0=[0.91, 80,0.7, 3000,0.7, 3000,0.7, 9000,0.7]+[1.5,0.03,2,1]*4
lo=[0.5, 20,0.3, 500,0.3, 500,0.3, 3000,0.3]+[0,1e-4,0.5,0.2]*4
hi=[1.5, 400,3, 10000,3, 10000,3, 20000,3]+[5,1,8,2.5]*4
best=None
for seed in range(4):
    rng=np.random.default_rng(seed); x0=np.array(P0)*(1+0.2*rng.standard_normal(len(P0))) if seed else np.array(P0)
    x0=np.clip(x0,np.array(lo)+1e-6,np.array(hi)-1e-6)
    r=least_squares(res,x0,bounds=(lo,hi),max_nfev=4000)
    e=20*np.log10(np.sqrt(np.mean(r.fun**2)))
    print(seed,"rms rel err",round(e,1),"dB"); 
    if best is None or r.cost<best.cost: best=r
print(" ".join(f"{v:.5g}" for v in best.x))
np.save("statfit_best.npy",best.x)
