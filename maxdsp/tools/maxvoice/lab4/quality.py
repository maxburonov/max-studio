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
    # ringing bands, not the sung note's harmonics: the spectrum on a 1/12-octave grid (each point = mean power over
    # +-1/24 oct), the strongest point over its 1-octave average, 800 Hz - 8 kHz (lower: the sung notes themselves)
    f,p=welch(x,sr,nperseg=8192)
    g=800*2**(np.arange(0,int(np.log2(8000/800)*12)+1)/12)
    L=np.array([10*np.log10(np.mean(p[(f>c*2**(-1/24))&(f<c*2**(1/24))])+1e-20) for c in g])
    G=np.array([10*np.log10(np.mean(p[(f>c*2**(-1/2))&(f<c*2**(1/2))])+1e-20) for c in g])
    return float(np.max(L-G))
def tres(x):
    # resonances moment by moment: 43 ms frames; per voiced frame the 1/3-octave level on a 1/12-octave grid 1-8 kHz
    # over its own +-0.75-octave average, the frame's strongest; the 90th percentile over the frames
    f,t,X=stft(x,sr,nperseg=2048,noverlap=1024); P=np.abs(X)**2
    g=1000*2**(np.arange(0,37)/12)
    idx=[(f>c*2**(-1/6))&(f<c*2**(1/6)) for c in g]; wid=[(f>c*2**(-0.75))&(f<c*2**(0.75)) for c in g]
    tot=10*np.log10(np.sum(P,0)+1e-20); act=np.where(tot>tot.max()-35)[0]
    ex=[]
    for j in act:
        p=P[:,j]; L=np.array([10*np.log10(np.mean(p[k])+1e-20) for k in idx]); G=np.array([10*np.log10(np.mean(p[k])+1e-20) for k in wid])
        ex.append(np.max(L-G))
    return float(np.percentile(ex,90)) if ex else 0.0
def mudmoments(x):
    # "bubnit" moment by moment: 43 ms voiced frames, 150-600 Hz over 1-4 kHz (dB); returns (median, p90, p90 - median)
    f,t,X=stft(x,sr,nperseg=2048,noverlap=1024); P=np.abs(X)**2
    lo=(f>=150)&(f<600); pr=(f>=1000)&(f<4000)
    tot=10*np.log10(np.sum(P,0)+1e-20); act=tot>tot.max()-35
    r=10*np.log10(np.sum(P[lo],0)+1e-20)-10*np.log10(np.sum(P[pr],0)+1e-20); r=r[act]
    return float(np.median(r)),float(np.percentile(r,90)),float(np.percentile(r,90)-np.median(r))
def sibilance(x):
    f,t,X=stft(x,sr,nperseg=1024); P=np.abs(X)**2
    hb=(f>4500)&(f<10000); bb=(f>200)&(f<3000)
    tot=10*np.log10(np.sum(P,0)+1e-20); act=tot>tot.max()-35
    r=10*np.log10(np.sum(P[hb],0)+1e-20)-10*np.log10(np.sum(P[bb],0)+1e-20)
    return float(np.percentile(r[act],98)-np.median(r[act]))   # how far the 's' moments stand over the normal tone
def sibpeak(x):
    # how loud the "s" gets: the 99th percentile of the 4.5-10 kHz band in 10 ms frames, re the integrated loudness
    f,t,X=stft(x,sr,nperseg=512,noverlap=0); P=np.abs(X)**2; hb=(f>4500)&(f<10000)
    e=10*np.log10(np.sum(P[hb],0)/512+1e-20); tot=10*np.log10(np.sum(P,0)/512+1e-20); act=tot>tot.max()-40
    return float(np.percentile(e[act],99)-lufs(x))
def air(x):
    # the normal tone's top: median of 4.5-10 kHz over 0.2-3 kHz on voiced (not sibilant) frames - so de-essing does not dull it
    f,t,X=stft(x,sr,nperseg=1024); P=np.abs(X)**2; hb=(f>4500)&(f<10000); bb=(f>200)&(f<3000)
    tot=10*np.log10(np.sum(P,0)+1e-20); act=tot>tot.max()-35
    r=10*np.log10(np.sum(P[hb],0)+1e-20)-10*np.log10(np.sum(P[bb],0)+1e-20)
    return float(np.median(r[act]))
def rumble(x):
    f,p=welch(x,sr,nperseg=8192); return 10*np.log10(np.sum(p[f<80])/np.sum(p)+1e-20)
def metrics(x):
    return dict(lufs=lufs(x),lra=lra(x),res=resonance(x),sib=sibilance(x),sibpk=sibpeak(x),air=air(x),rumble=rumble(x),tres=tres(x),ltas=ltas(x).tolist())
