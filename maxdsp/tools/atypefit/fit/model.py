import numpy as np, re
SR=48000.0
FQ=np.geomspace(30,18000,60)
DEF=dict(A=0.29,mix=1.0,glo=0,glm=0,ghm=0,ghi=0,xlo=80.0,xmid=3000.0,xhi=9400.0,out=0.0,hr=16.0,ratio='Limit',mode='Excite',scf='Off',atk=0.0,rel=0.0)
def setting(name):
    d=dict(DEF)
    if name in ('default','default_again'): return d
    k,v=name.split('_-_',1)
    num=lambda s: -np.inf if 'Inf' in s else float(re.findall(r'-?[\d.]+',s)[0])
    if k=='Amount': d['A']=num(v)/100
    elif k=='Mix': d['mix']=num(v)/100
    elif k=='Gain_Lo': d['glo']=num(v)
    elif k=='Gain_Lo_Mid': d['glm']=num(v)
    elif k=='Gain_Hi_Mid': d['ghm']=num(v)
    elif k=='Gain_Hi': d['ghi']=num(v)
    elif k=='Xover_Lo': d['xlo']=num(v)
    elif k=='Xover_Mid': d['xmid']=num(v)*(1000 if 'k' in v else 1)
    elif k=='Xover_Hi': d['xhi']=num(v)*1000
    elif k=='Output': d['out']=num(v)
    elif k=='Headroom': d['hr']=num(v)
    elif k=='Ratio': d['ratio']=v
    elif k=='Mode': d['mode']=v
    elif k=='SC_Filt': d['scf']=v
    elif k=='Atk_Knee': d['atk']=num(v)
    elif k=='Release': d['rel']=num(v)
    return d
def biq(typ,f0,Q,f):
    w0=2*np.pi*f0/SR; al=np.sin(w0)/(2*Q); c=np.cos(w0)
    if typ=='lp': b=[(1-c)/2,1-c,(1-c)/2]
    else: b=[(1+c)/2,-(1+c),(1+c)/2]
    a=[1+al,-2*c,1-al]
    z=np.exp(-1j*2*np.pi*f/SR)
    return (b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)
def bands(d,f,p):
    q=p['Q']
    F1=biq('lp',d['xlo'],q[0],f)
    F2=biq('hp',d['xlo'],q[1],f)*biq('lp',d['xmid'],q[2],f)
    F3=biq('hp',d['xmid'],q[3],f)
    F4=biq('hp',d['xhi'],q[4],f)
    return [F1,F2,F3,F4]
def softplus(u): return np.where(u>30,u,np.log1p(np.exp(np.minimum(u,30))))
def gainDb(b,e,d,p):
    B=p['B0'][b]+p['B'][b]*d['A']
    T=p['T'][b]-p['tau']*B
    s=p['sl'][b] if d['ratio']=='Limit' else p['sc'][b]
    k=p['k'][b]
    return B - s*k*softplus((e-T)/k)
def respond(d,f,Lpk,p):
    """steady sine of peak level Lpk (dBFS) at f: complex gain"""
    Fs=bands(d,f,p); g=[d['glo'],d['glm'],d['ghm'],d['ghi']]
    wet=0
    for b in range(4):
        if np.isneginf(g[b]): continue
        e=Lpk+20*np.log10(np.abs(Fs[b])+1e-12)+(d['hr']-16)
        wet=wet+p['c'][b]*10**(g[b]/20)*(10**(gainDb(b,e,d,p)/20)-1)*Fs[b]
    y=1+d['mix']*wet
    return y*10**(d['out']/20)
