import numpy as np,subprocess,sys
from scipy.signal import correlate
B="/mnt/user-data/uploads/Plugin Lab/Instinct 1 test/"
sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
def align(x,y):
    n=min(len(x),sr*3); c=correlate(y[:n+sr].mean(1),x[:n].mean(1),'full',method='fft'); lag=np.argmax(np.abs(c))-(n-1)
    return y[lag:lag+len(x)],lag
LAT=10480
def out(run,name):
    y=load(B+'Instinct/'+run+'/'+name); return y[LAT:]
def sig(name): return load(B+'_signals/'+name)
db=lambda v:20*np.log10(np.maximum(v,1e-12))
print('== frequency response (output/input, 1/6 oct smoothed, dB re 1 kHz) ==')
fq=[30,50,80,100,150,200,300,500,800,1000,2000,3000,5000,7000,10000,12000,15000,18000]
for run in ['asis_default','asis_driven','asis_driven_hard']:
  for name in ['sweep_-30.wav','sweep_-18.wav','sweep.wav','sweep_-6.wav']:
    try: y=out(run,name)
    except Exception: continue
    if len(y)==0: continue
    x=sig(name); n=len(x)
    X=np.fft.rfft(x.mean(1),2*n); Y=np.fft.rfft(y[:n].mean(1) if len(y)>=n else np.pad(y.mean(1),(0,n-len(y))),2*n)
    f=np.fft.rfftfreq(2*n,1/sr); H=np.abs(Y)/(np.abs(X)+1e-9*np.abs(X).max())
    def at(c):
        k=(f>c/2**(1/12))&(f<c*2**(1/12)); return db(np.sqrt(np.mean(H[k]**2)))
    ref=at(1000)
    print(f'{run[5:]:12s} {name:14s} 1k={ref:+5.1f} |',' '.join(f'{at(c)-ref:+5.1f}' for c in fq))
print('freqs',fq)
print('== static level curve (fundamental, steady part) ==')
for run in ['asis_default','asis_driven','asis_driven_hard']:
  for name,f0 in [('levels.wav',1000),('levels_100hz.wav',100)]:
    x=sig(name); y=out(run,name); rows=[]
    for k in range(17):
        a=int((k*0.4+0.15)*sr); b=int((k*0.4+0.35)*sr); seg=y[a:b].mean(1); xs=x[a:b].mean(1)
        t=np.arange(len(seg))/sr; w=np.hanning(len(seg))
        def amp(s,ff): return 2*abs(np.sum(s*w*np.exp(-2j*np.pi*ff*t)))/np.sum(w)
        ain=amp(xs,f0); ao=amp(seg,f0); h=[amp(seg,f0*m) for m in range(2,6)]
        thd=db(np.sqrt(sum(v*v for v in h))/(ao+1e-12))
        rows.append((db(ain),db(ao),thd,[db(v/(ao+1e-12)) for v in h[:3]]))
    print(run[5:],name)
    for r in rows[::2]: print(f'   in {r[0]:6.1f}  out {r[1]:6.1f}  gain {r[1]-r[0]:+5.1f}  THD {r[2]:6.1f}  H2 {r[3][0]:6.1f} H3 {r[3][1]:6.1f} H4 {r[3][2]:6.1f}')
print('== attack / release (1 kHz, 2 ms RMS) ==')
for run in ['asis_default','asis_driven']:
  for name in ['attrel.wav','attrel_10db.wav']:
    try: y=out(run,name)
    except Exception: continue
    if len(y)==0: continue
    x=sig(name); m=y.mean(1); w=int(.002*sr)
    e=np.sqrt(np.convolve(m**2,np.ones(w)/w,'same'))*np.sqrt(2); ex=np.sqrt(np.convolve(x.mean(1)**2,np.ones(w)/w,'same'))*np.sqrt(2)
    g=db(e[:len(ex)])-db(ex[:len(e)])
    def tc(s0,s1):
        seg=g[s0:s1]; fin=np.median(seg[-int(.1*sr):]); st=seg[int(.003*sr)]; tot=fin-st
        if abs(tot)<.3: return st,fin,None
        k=np.argmax(np.abs(seg-st)>=abs(tot)*0.632); return st,fin,k/sr*1000
    a=tc(sr*1,sr*2); r=tc(sr*2,int(sr*3.9))
    print(f'{run[5:]:10s} {name:16s} loud: gain {a[0]:+.1f} -> {a[1]:+.1f} dB, attack(63%) {a[2]} ms | quiet again: {r[0]:+.1f} -> {r[1]:+.1f} dB, release(63%) {r[2]} ms')
