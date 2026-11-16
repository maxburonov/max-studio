import numpy as np
from scipy.signal import butter,sosfilt,lfilter,sosfreqz,freqz,csd,cheby1,bessel
from scipy.optimize import minimize
exec(open('h.py').read().split("for nm in")[0])
y=ld(B+'learn/m_Vocal_1 modules/EQ.wav'); n=min(len(y),len(r)); y=y[:n]; rr=r[:n]
f,h,coh=H(y,rr); _,Pxx=welch(rr,sr,nperseg=8192)
w=Pxx*coh; k=(f>30)&(f<20000)
def peq(f0,g,q):
    A=10**(g/40); ww=2*np.pi*f0/sr; al=np.sin(ww)/(2*q)
    b=np.array([1+al*A,-2*np.cos(ww),1-al*A]); a=np.array([1+al/A,-2*np.cos(ww),1-al/A]); return b/a[0],a/a[0]
def resp(p,N,kind):
    fc,g,f0,q=p
    if kind=='bw': sos=butter(N,fc,'hp',fs=sr,output='sos')
    elif kind=='lr': sos=np.vstack([butter(N//2,fc,'hp',fs=sr,output='sos')]*2)
    _,hh=sosfreqz(sos,f[k],fs=sr); b,a=peq(f0,g,q); _,hb=freqz(b,a,f[k],fs=sr); return hh*hb,sos,(b,a)
def err(p,N,kind):
    hh,_,_=resp(p,N,kind); return np.sum(w[k]*np.abs(hh-h[k])**2)/np.sum(w[k]*np.abs(h[k])**2)
best=None
for kind in ['bw','lr']:
  for N in [2,4,6,8]:
    if kind=='lr' and N%2: continue
    rs=minimize(err,[136,-3,6842,3],args=(N,kind),method='Nelder-Mead',options={'maxiter':2000,'xatol':1e-3,'fatol':1e-9})
    e=10*np.log10(rs.fun); print(kind,N,np.round(rs.x,2),'%.1f dB'%e)
    if best is None or e<best[0]: best=(e,kind,N,rs.x)
e,kind,N,p=best
_,sos,(b,a)=resp(p,N,kind)
z=lfilter(b,a,sosfilt(sos,rr)); s=slice(sr*2,n-sr)
print('best',kind,N,p,'time-domain null %.1f dB (do nothing %.1f)'%(10*np.log10(np.mean((z[s]-y[s])**2)/np.mean(y[s]**2)),10*np.log10(np.mean((rr[s]-y[s])**2)/np.mean(y[s]**2))))
