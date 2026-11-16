import numpy as np,subprocess,os
from scipy.signal import welch
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
d=load(B+'asis_default/voice.wav')
fb=[125,250,500,1000,2000,4000,8000,12000]
def bands(s):
    f,p=welch(s,sr,nperseg=8192); return np.array([10*np.log10(np.mean(p[(f>c/2**.5)&(f<c*2**.5)])+1e-20) for c in fb])
bd=bands(d.mean(1)); sd=(d[:,0]-d[:,1])/2
print('setting'.ljust(30),'diff vs default  S/M   |',' '.join(f'{c:>6}' for c in fb))
for nm in sorted(os.listdir(B)):
    p=B+nm+'/voice.wav'
    if not os.path.exists(p) or nm=='asis_default': continue
    y=load(p); n=min(len(y),len(d)); e=y[:n]-d[:n]
    df=10*np.log10(np.mean(e**2)/np.mean(d[:n]**2)+1e-30)
    s=(y[:,0]-y[:,1])/2; sm=10*np.log10(np.mean(s**2)/np.mean(y.mean(1)**2)+1e-30)
    print(nm[5:].ljust(30),f'{df:8.1f}  {sm:6.1f} |',' '.join(f'{v:6.1f}' for v in bands(y.mean(1))-bd) if df>-200 else '  (identical)')
print('default S/M %.1f'%(10*np.log10(np.mean(sd**2)/np.mean(d.mean(1)**2))))
