import numpy as np,subprocess
from scipy.signal import correlate,welch
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
for nm in ['default','Width_Delay_-_5.0','Width_Delay_-_11.3','Width_Delay_-_17.5','Width_Delay_-_23.8','Width_Delay_-_30.0','Width_Detune_-_0.0','Width_Detune_-_15.0','Width_Detune_-_30.0']:
    y=load(B+'asis_'+nm+'/voice.wav'); d=load(B+'asis_default/voice.wav')
    # the width part = this render minus a render without it is not available; use L-R (side) which holds width + reverb/delay side
    s=(y[:,0]-y[:,1])/2; m=(y[:,0]+y[:,1])/2
    a=m[sr*2:sr*12]; b=s[sr*2:sr*12]
    c=correlate(b,a,'full',method='fft'); mid=len(a)-1; seg=c[mid-sr//10:mid+sr//10]; k=np.argmax(np.abs(seg))-sr//10
    print(f'{nm:22s} side-mid xcorr peak at {k/48:+7.2f} ms  ({np.max(np.abs(seg))/np.sqrt(np.sum(a**2)*np.sum(b**2)):.3f})  side diff vs default {10*np.log10(np.mean((s-(d[:,0]-d[:,1])/2)**2)/np.mean(m**2)):.1f} dB')
