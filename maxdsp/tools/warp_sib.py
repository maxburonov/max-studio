# what S / SH become in a warped vocal: python3 warp_sib.py in.wav name  (needs /tmp/sib/old, /tmp/sib/new from warp_sib_test.sh)
import sys,subprocess,numpy as np,soundfile as sf
from scipy.signal import butter,sosfiltfilt
from scipy.ndimage import uniform_filter1d as uf
src,name=sys.argv[1:3]; R=float(sys.argv[3]) if len(sys.argv)>3 else .10
x,sr=sf.read(src,always_2d=True); x=x[:sr*120,:1].mean(1); sf.write('/tmp/sib/in.wav',x,sr,subtype='FLOAT')
rng=np.random.default_rng(3); L=len(x)/sr
s=[0.]; 
while s[-1]<L-3: s.append(s[-1]+rng.uniform(.5,1.4))
r=rng.uniform(1-R,1+R,len(s)-1); d=np.r_[0,np.cumsum(np.diff(s)*r)]
np.savetxt('/tmp/sib/m.txt',np.c_[s,d],fmt='%.9f')
hp=butter(4,4000,'hp',fs=sr,output='sos'); h=sosfiltfilt(hp,x)
w=int(.01*sr); eh=uf(h**2,w); ex=uf(x**2,w)
on=(eh>.45*ex)&(ex>10**(-4.6)); e=np.flatnonzero(np.diff(np.r_[0,on.astype(int),0])); seg=[(a,b) for a,b in zip(e[::2],e[1::2]) if (b-a)/sr>.05]
f=lambda t:np.interp(t,s,d)
def env(y,ms=4): return 10*np.log10(uf(y**2,int(ms*sr/1000))+1e-12)
def run(tag,exe,fade):
    out=f'/tmp/sib/{name}_{tag}.wav'; subprocess.run([exe,'/tmp/sib/in.wav',out,'/tmp/sib/m.txt',str(fade)],check=True)
    y,_=sf.read(out); hy=sosfiltfilt(hp,y); xm=[];ok=[];dip=[]
    es=env(h); eo=env(hy)
    for a,b in seg:
        c=(a+b)//2; n=int(.02*sr); t=x[c-n:c+n]; p=int(f(c/sr)*sr); m=int(.05*sr); z=y[max(0,p-n-m):p+n+m]
        if len(z)<2*n+2*m: continue
        cc=np.correlate(z,t,'valid'); en=np.sqrt(np.convolve(z**2,np.ones(2*n),'valid')*np.sum(t**2))+1e-12; q=(cc/en).max(); xm.append(q)
        A=int(f(a/sr)*sr)+w;B=int(f(b/sr)*sr)-w; g=lambda v:np.std(v-uf(v,int(.05*sr)))
        dip.append(g(eo[A:B])-g(es[a+w:b-w]))
    # timing: envelope match in 0.5 s windows
    ex_=uf(np.abs(x),int(.01*sr)); ey=uf(np.abs(y),int(.01*sr)); off=[];k=48
    for t0 in np.arange(1,d[-1]-2,.5):
        tt=np.arange(0,.5,k/sr)+t0; st=np.interp(tt,d,s); J=np.arange(int(st[0]*sr),min(len(x),int(st[-1]*sr)+2)); a=np.interp(st*sr,J,ex_[J])
        if a.max()<.02 or a.std()<.3*a.mean(): continue
        I=np.arange(int((t0-.05)*sr),min(len(y),int((t0+.56)*sr))); best=max(((np.corrcoef(a,np.interp((tt+l)*sr,I,ey[I]))[0,1],l) for l in np.arange(-.04,.0401,.001))); off.append(best[1]*1000)
    # clicks at the markers: energy over 6 kHz within 1 ms of the marker / around it (excluding S)
    cl=[]
    for dd,ss in zip(d[1:-1],s[1:-1]):
        i=int(dd*sr); j=int(ss*sr)
        if on[max(0,j-1500):j+1500].any() or ex[j]<1e-5: continue
        q=lambda v,i:(lambda z:20*np.log10(z[1500-330:1500+20].max()/(np.median(np.sort(z)[-150:])+1e-9)))(np.abs(np.diff(v[i-1500:i+1500],3))); cl.append(q(y,i)-q(x,j))
    xm=np.array(xm);off=np.array(off);cl=np.array(cl)
    print(f'{name:10s}{tag:10s} S:{len(xm)}  intact(>.95) {np.mean(xm>.95)*100:4.0f}%  match {xm.mean():.3f}  extra ripple {np.mean(dip):+.2f} dB  timing mean {off.mean():+.1f} abs {np.abs(off).mean():.1f} p95 {np.percentile(np.abs(off),95):.0f} ms  marker clicks (6 dB over the source) {np.sum(cl>6)}/{len(cl)}')
run('old','/tmp/sib/old',0); run('new_nofade','/tmp/sib/new',0); run('new','/tmp/sib/new',6)
