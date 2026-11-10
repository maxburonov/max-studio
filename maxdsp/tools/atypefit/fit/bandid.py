import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from model import biq, SR
from scipy.optimize import minimize
F=np.load('/tmp/claude-0/at/feat.npy',allow_pickle=True).item()
FQ=np.geomspace(30,18000,60)
def fo(typ,f0,f):
    # first order (bilinear)
    K=np.tan(np.pi*f0/SR); z=np.exp(-1j*2*np.pi*f/SR)
    if typ=='lp': return K*(1+z)/((K+1)+(K-1)*z)
    return (1-z)/((K+1)+(K-1)*z)
def D(s,b):
    return F[s][1]-F[s.replace('X','') if False else s][1]
H0=F['default'][1]
Db={b:H0-F[b+'_-_-Inf'][1] for b in ['Gain_Lo','Gain_Lo_Mid','Gain_Hi_Mid','Gain_Hi']}
def filt(b,v,f):
    if b=='Gain_Lo': return biq('lp',v[0],v[1],f)
    if b=='Gain_Lo_Mid': return fo('hp',v[0],f)*fo('lp',v[1],f)
    if b=='Gain_Hi_Mid': return biq('hp',v[0],v[1],f)
    return biq('hp',v[0],v[1],f)
init={'Gain_Lo':[80,0.7],'Gain_Lo_Mid':[80,3000],'Gain_Hi_Mid':[3000,0.7],'Gain_Hi':[9400,0.7]}
for b,v0 in init.items():
    d=Db[b]; m=np.abs(d)>10**(-30/20)
    cost=lambda v: np.sum((np.angle(d[m]/filt(b,v,FQ[m])))**2)
    r=minimize(cost,v0,method='Nelder-Mead',options={'xatol':1e-3,'maxiter':4000})
    g=d/filt(b,r.x,FQ)
    print(b,'params',np.round(r.x,3),'phase rms %.1f°'%np.degrees(np.sqrt(r.fun/m.sum())))
    print('   G(dB) along f:',' '.join('%.1f'%(20*np.log10(abs(g[i]))) for i in range(0,60,4)))
    print('   band level e :',' '.join('%.0f'%(-12+20*np.log10(abs(filt(b,r.x,FQ[i])))) for i in range(0,60,4)))
