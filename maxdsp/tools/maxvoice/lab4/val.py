import numpy as np,subprocess,re
from scipy.signal import butter,sosfilt,lfilter
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4 test/Instinct/asis_default/learn/"
sr=48000; L=10465
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)[L:].mean(1)
def par(v):
    d={}
    for l in open(B+f'm_Vocal_{v} params.txt'):
        m=re.match(r'[* ] (.+?) = (.+?) \|',l)
        if m: d[m.group(1)]=m.group(2)
    return d
def peq(f0,g,q):
    A=10**(g/40); w=2*np.pi*f0/sr; al=np.sin(w)/(2*q)
    b=np.array([1+al*A,-2*np.cos(w),1-al*A]); a=np.array([1+al/A,-2*np.cos(w),1-al/A]); return b/a[0],a/a[0]
def eqmodel(r,d):
    fc=0.9515*float(d['EQ Low Cut']); sos=np.vstack([butter(4,fc,'hp',fs=sr,output='sos')]*2)
    b,a=peq(float(d['EQ Bell 2 Freq']),-2.80,3.64/3*float(d['EQ Bell 2 Q'])); return lfilter(b,a,sosfilt(sos,r))
cp=np.load('comp_best.npy')
def cm(r):
    r.astype(np.float32).tofile('in.f32'); subprocess.run(['./cm','in.f32','out.f32','48000']+[f'{v:.6g}' for v in cp],check=True)
    return np.fromfile('out.f32',np.float32).astype(np.float64)
def nd(a,b):
    n=min(len(a),len(b)); s=slice(sr*2,n-sr); return 10*np.log10(np.mean((a[s]-b[s])**2)/np.mean(b[s]**2))
for v in [1,2,6]:
    d=par(v); off=load(B+f'm_Vocal_{v} modules/all off.wav')
    for mod,fn in [('EQ',eqmodel),('Compress',lambda r,d: cm(r))]:
        y=load(B+f'm_Vocal_{v} modules/{mod}.wav'); z=fn(off,d)
        print(f'Vocal {v:2d} {mod:9s} null {nd(z,y):6.1f} dB   (do nothing {nd(off,y):6.1f})   lowcut {d["EQ Low Cut"]} bell2 {d["EQ Bell 2 Freq"]} rel {d["Compress Release"]}')
