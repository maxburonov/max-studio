import numpy as np, json, sys
from scipy.signal import welch, stft
G=sys.argv[1]; sr=48000
v=np.fromfile(G+'/voc.f32',np.float32); r=np.fromfile(G+'/ref.f32',np.float32)
# pick the busiest 6 s window of the vocal
hop=sr//10; e=np.array([np.sqrt(np.mean(v[i:i+hop]**2)) for i in range(0,len(v)-hop,hop)])
win=60; act=np.convolve((e>e.max()*0.08).astype(float),np.ones(win),'valid'); st=int(np.argmax(act))*hop
seg=v[st:st+6*sr]; seg=seg/np.max(np.abs(seg))*0.9
N=700
cols=np.array_split(seg,N)
wmax=[float(c.max()) for c in cols]; wmin=[float(c.min()) for c in cols]; wrms=[float(np.sqrt(np.mean(c**2))) for c in cols]
# compressor (opto-like): envelope in dB, thr -21 dBFS rel, ratio 3, att 12 ms rel 120 ms
x=seg; lvl=20*np.log10(np.abs(x)+1e-9); a=np.exp(-1/(0.012*sr)); rl=np.exp(-1/(0.12*sr))
env=-120.0; grs=np.zeros(len(x)); thr=-21
for i in range(0,len(x),16):
    l=lvl[i]; c=a if l>env else rl; env=c*env+(1-c)*l
    o=max(0,env-thr); grs[i:i+16]=o*(1-1/3)
gr=[float(np.max(c)) for c in np.array_split(grs,N)]
# log-frequency bins
fb=np.geomspace(30,20000,320)
def ltas(s):
    f,p=welch(s,sr,nperseg=8192); db=10*np.log10(np.interp(fb,f,p)+1e-14)
    k=np.ones(5)/5; return np.convolve(db,k,'same')
lv=ltas(v[:120*sr]); lr=ltas(r[:120*sr]); off=np.max(lv)
lv-=off; lr-=np.max(lr)
# short-time spectra frames (for a natural analyzer + animation)
f,t,Z=stft(seg,sr,nperseg=4096,noverlap=4096-2400)
mag=20*np.log10(np.abs(Z)+1e-9)
frames=[]
for j in range(mag.shape[1]):
    d=np.interp(fb,f,mag[:,j]); d=np.convolve(d,np.ones(3)/3,'same'); frames.append([round(float(q),1) for q in d-off-25])
# de-ess band activity
fS=(f>5000)&(f<9500); band=10*np.log10(np.mean(np.abs(Z[fS])**2,axis=0)+1e-14); band=band-band.max()
# harmonics of tube-ish curve on a sine
ph=np.arange(48000)/48000*2*np.pi*100; ys=np.tanh(2.4*np.sin(ph)+0.35)-np.tanh(0.35)
H=np.abs(np.fft.rfft(ys*np.hanning(len(ys))))[[100*k for k in range(1,11)]]; H=20*np.log10(H/H[0])
# stereo cloud from real samples with an 8 ms Haas + 20 % doubler
d=int(0.008*sr); L=seg[d:]; R=0.8*seg[d:]+0.45*seg[:-d]
idx=np.linspace(0,len(L)-1,1600).astype(int); M=(L+R)[idx]/2; S=(L-R)[idx]/2
out=dict(wmax=wmax,wmin=wmin,wrms=wrms,gr=gr,fb=[float(q) for q in fb],lv=[round(float(q),1) for q in lv],lr=[round(float(q),1) for q in lr],
 frames=frames,band=[round(float(q),1) for q in band],harm=[round(float(q),1) for q in H],ms=[[round(float(a),3),round(float(b),3)] for a,b in zip(M,S)])
open(G+'/data.js','w').write('window.VD='+json.dumps(out)+';')
print(len(frames),'frames; gr max',max(gr),'harm',out['harm'][:5])
# pitch track (YIN-lite) of the same 6 s segment
def f0(fr):
    fr=fr-fr.mean(); n=len(fr); lo,hi=int(sr/900),int(sr/70)
    d=np.array([np.sum((fr[:n-hi]-fr[t:n-hi+t])**2) for t in range(lo,hi)])
    c=d/ (np.cumsum(d)/np.arange(1,len(d)+1)+1e-12)
    i=np.argmin(c); return (sr/(i+lo), c[i])
hopp=int(0.02*sr); P=[]
for i in range(0,len(seg)-2048,hopp):
    fr=seg[i:i+2048]
    if np.sqrt(np.mean(fr**2))<0.02: P.append(None); continue
    f,q=f0(fr); P.append(round(float(69+12*np.log2(f/440)),2) if q<0.35 else None)
out['pitch']=P
open(G+'/data.js','w').write('window.VD='+json.dumps(out)+';')
print('pitch frames',len(P),'voiced',sum(p is not None for p in P), 'range',min(p for p in P if p),max(p for p in P if p))
