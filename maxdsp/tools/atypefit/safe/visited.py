# which cells of the gain table [band level -72..+18 dB, 3 dB apart] the Lab signals reach in each band (default knobs,
# the fitted detector): the cells no measurement reached are not constrained by the fit
import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from scipy.signal import butter, lfilter, bilinear
from dyn import sig, SR
ft=np.load('/tmp/claude-0/at/ft8.npy')
def lp2(f,q=.7071):
    w=np.tan(np.pi*f/SR); k=w; n=1/(1+k/q+k*k); return [k*k*n,2*k*k*n,k*k*n],[1,2*(k*k-1)*n,(1-k/q+k*k)*n]
def hp2(f,q=.7071):
    k=np.tan(np.pi*f/SR); n=1/(1+k/q+k*k); return [n,-2*n,n],[1,2*(k*k-1)*n,(1-k/q+k*k)*n]
def bands(x):
    lo=lfilter(*lp2(80),x); hm=lfilter(*hp2(3000),x); hi=lfilter(*hp2(9400*ft[2],ft[3]),x)
    return [lo,x-lo-hm,hm,hi]
ca=1-np.exp(-1/(0.001*ft[4]*SR)); cr=1-np.exp(-1/(0.001*ft[6]*SR))
def env(r):
    e=np.zeros_like(r); v=0.0
    # fast enough: 8 s signals
    for i,s in enumerate(r): v+=(ca if s>v else cr)*(s-v); e[i]=v
    return e
cnt=np.zeros((4,31))
for name in ('levels','sweep','voice','attrel'):
    x=sig(name); x=np.max(np.abs(x),1) if False else x[:,0]
    for b,y in enumerate(bands(x)):
        lev=20*np.log10(env(np.abs(y)[::1])+1e-12)+ft[8]
        j=np.clip(np.round((lev+72)/3),0,30).astype(int); cnt[b]+=np.bincount(j,minlength=31)
np.save('/tmp/claude-0/at/san/visited.npy',cnt)
np.set_printoptions(linewidth=250)
for b in range(4): print(b,' '.join('%d'%(1 if c>480 else 0) for c in cnt[b]))
