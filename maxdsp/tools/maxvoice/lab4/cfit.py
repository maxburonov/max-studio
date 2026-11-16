import numpy as np,subprocess,sys,os
from scipy.optimize import minimize
exec(open('h.py').read().split("for nm in")[0])
y=ld(B+'learn/m_Vocal_1 modules/Compress.wav'); n=min(len(y),len(r)); y=y[:n]; rr=r[:n].astype(np.float32)
rr.tofile('in.f32'); s=slice(sr*2,n-sr)
def run(p):
    subprocess.run(['./cm','in.f32','out.f32','48000']+[f'{v:.6g}' for v in p],check=True)
    return np.fromfile('out.f32',np.float32).astype(np.float64)
def err(p):
    z=run(p); return 10*np.log10(np.mean((z[s]-y[s])**2)/np.mean(y[s]**2)+1e-12)
names='inputDb thr ratio knee atk rel slowA slowR prog rms scHz h2 h3 colGr lowSh highSh makeup'.split()
p0=[0,-30,3,10,5,120,0,0,0,10,0,0,0,10,1.5,1.5,2]
print('do nothing %.1f'%(10*np.log10(np.mean((rr[s]-y[s])**2)/np.mean(y[s]**2))))
print('start %.1f'%err(p0))
lo=np.array([-12,-60,1.0,0,0.05,5,0,0,0,0,0,0,0,1,-8,-8,-12]); hi=np.array([12,0,30,40,100,2000,500,5000,1,100,500,3,3,40,8,8,30])
def errc(q):
    p=np.clip(q,lo,hi); return err(p)+0.0*np.sum((q-p)**2)
best=p0
for it in range(3):
    rs=minimize(errc,best,method='Nelder-Mead',options={'maxiter':900,'maxfev':900,'xatol':1e-3,'fatol':1e-4,'adaptive':True})
    best=list(np.clip(rs.x,lo,hi)); print('round',it,'%.2f dB'%rs.fun,flush=True)
print(dict(zip(names,np.round(best,4)))); np.save('comp_best.npy',best)
