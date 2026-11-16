# result-quality metrics of a processed vocal (no reference needed) - docs/maxvoice/better.md
import numpy as np,subprocess,sys,json
from scipy.signal import welch,stft,lfilter
sr=48000
def kw(x):
    b1=[1.53512485958697,-2.69169618940638,1.19839281085285]; a1=[1,-1.69065929318241,0.73248077421585]
    return lfilter([1,-2,1],[1,-1.99004745483398,0.99007225036621],lfilter(b1,a1,x))
def blocks(x,w):
    y=kw(x); n=int(w*sr); h=n//4 if w<1 else int(.1*sr)
    return np.array([np.mean(y[i:i+n]**2) for i in range(0,len(y)-n,h)])
def lufs(x):
    ms=blocks(x,.4); l=-0.691+10*np.log10(ms+1e-20); g=ms[l>-70]
    if len(g)==0: return -100
    L=-0.691+10*np.log10(np.mean(g)); g2=ms[(l>-70)&(l>L-10)]; return -0.691+10*np.log10(np.mean(g2))
def lra(x):
    st=-0.691+10*np.log10(blocks(x,3.0)+1e-20); L=lufs(x); st=st[(st>-70)&(st>L-20)]
    return np.percentile(st,95)-np.percentile(st,10) if len(st)>5 else 0
cent=200*2**(np.arange(0,int(np.log2(12000/100)*3)+1)/3)/2  # 100 Hz .. 12 kHz, 1/3 oct
def ltas(x):
    f,p=welch(x,sr,nperseg=8192); act=x
    return np.array([10*np.log10(np.mean(p[(f>c/2**(1/6))&(f<c*2**(1/6))])+1e-20) for c in cent])
def resonance(x):
    f,p=welch(x,sr,nperseg=16384); L=10*np.log10(p+1e-20); k=(f>200)&(f<8000)
    lf=np.log2(np.maximum(f,1)); sm=np.array([np.mean(L[(lf>a-0.5)&(lf<a+0.5)]) for a in lf[k]])
    return float(np.max(L[k]-sm))       # strongest narrow peak over the 1-octave average
def sibilance(x):
    f,t,X=stft(x,sr,nperseg=1024); P=np.abs(X)**2
    hb=(f>4500)&(f<10000); bb=(f>200)&(f<3000)
    tot=10*np.log10(np.sum(P,0)+1e-20); act=tot>tot.max()-35
    r=10*np.log10(np.sum(P[hb],0)+1e-20)-10*np.log10(np.sum(P[bb],0)+1e-20)
    return float(np.percentile(r[act],98)-np.median(r[act]))   # how far the 's' moments stand over the normal tone
def rumble(x):
    f,p=welch(x,sr,nperseg=8192); return 10*np.log10(np.sum(p[f<80])/np.sum(p)+1e-20)
def metrics(x):
    return dict(lufs=lufs(x),lra=lra(x),res=resonance(x),sib=sibilance(x),rumble=rumble(x),ltas=ltas(x).tolist())
