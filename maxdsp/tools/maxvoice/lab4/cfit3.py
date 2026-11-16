import numpy as np,subprocess
from scipy.optimize import minimize
exec(open('val.py').read().split("cp=np.load")[0])
ins=[];outs=[];segs=[];pos=0;gap=np.zeros(sr*2)
for v in [1,2,6]:
    off=load(B+f'm_Vocal_{v} modules/all off.wav'); y=load(B+f'm_Vocal_{v} modules/Compress.wav'); n=min(len(off),len(y))
    ins+= [off[:n],gap]; outs+=[y[:n],gap]; segs.append((pos+sr*2,pos+n-sr)); pos+=n+len(gap)
X=np.concatenate(ins).astype(np.float32); Y=np.concatenate(outs); X.tofile('in3.f32')
def run(p):
    subprocess.run(['./cm','in3.f32','out3.f32','48000']+[f'{v:.6g}' for v in p],check=True); return np.fromfile('out3.f32',np.float32).astype(np.float64)
def errs(p):
    z=run(p); return [10*np.log10(np.mean((z[a:b]-Y[a:b])**2)/np.mean(Y[a:b]**2)) for a,b in segs]
lo=np.array([-12,-60,1.0,0,0.05,5,0,0,0,0,0,0,0,1,-8,-8,-12]); hi=np.array([12,0,30,40,100,2000,500,5000,1,100,500,3,3,40,8,8,30])
def f(q): return float(np.mean(errs(np.clip(q,lo,hi))))
best=list(np.load('comp_best.npy')); print('start',np.round(errs(best),1),flush=True)
for it in range(4):
    rs=minimize(f,best,method='Nelder-Mead',options={'maxfev':700,'adaptive':True}); best=list(np.clip(rs.x,lo,hi))
    print('round',it,np.round(errs(best),1),flush=True); np.save('comp3_best.npy',best)
print(np.round(best,4).tolist())
