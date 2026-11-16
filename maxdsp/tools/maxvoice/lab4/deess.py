import numpy as np,subprocess
from scipy.signal import welch,stft
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; sr=48000; L=10454
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)[L:L+15*sr].mean(1)
d=load(B+'asis_default/voice.wav')
f,t,D=stft(d,sr,nperseg=1024)
hb=(f>4500)&(f<10000); lb=(f>300)&(f<3000)
sib=10*np.log10(np.sum(np.abs(D[hb])**2,0)+1e-20)-10*np.log10(np.sum(np.abs(D[lb])**2,0)+1e-20)
loud=10*np.log10(np.sum(np.abs(D)**2,0)+1e-20); act=loud>loud.max()-40
S=act&(sib>np.percentile(sib[act],90)); N=act&(sib<np.percentile(sib[act],50))
print('frames: sibilant',S.sum(),'normal',N.sum())
for v in [0,25,50,75,100]:
    y=load(B+f'asis_De-ess_-_{v}/voice.wav'); _,_,Y=stft(y,sr,nperseg=1024)
    g=10*np.log10(np.sum(np.abs(Y[hb])**2,0)+1e-20)-10*np.log10(np.sum(np.abs(D[hb])**2,0)+1e-20)
    gl=10*np.log10(np.sum(np.abs(Y[lb])**2,0)+1e-20)-10*np.log10(np.sum(np.abs(D[lb])**2,0)+1e-20)
    print(f'De-ess {v:3d}: 4.5-10 kHz change on sibilant frames {np.median(g[S]):+5.2f} dB, on normal {np.median(g[N]):+5.2f}; 0.3-3 kHz {np.median(gl[act]):+5.2f}   (default De-ess was 22 -> learnt 23)')
