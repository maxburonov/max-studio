import numpy as np,subprocess
from scipy.signal import find_peaks
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; S="/mnt/user-data/uploads/Plugin Lab/Instinct 1 test/_signals/"
sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
x=load(S+'voice.wav')[:,0]
def wetir(a,b,T=2.5):
    ya=load(B+a+'/voice.wav'); yb=load(B+b+'/voice.wav'); w=ya-yb
    N=1<<int(np.ceil(np.log2(len(w)+len(x)))); X=np.fft.rfft(x,N); out=[]
    for c in range(2):
        W=np.fft.rfft(w[:,c],N); H=W*np.conj(X)/(np.abs(X)**2+3e-2*np.median(np.abs(X)**2)); out.append(np.fft.irfft(H,N)[10454-200:10454+int(T*sr)])
    print(a,'wet rms re dry: %.1f dB'%(10*np.log10(np.mean(w**2)/np.mean(yb**2))), ' null of the two renders: same?')
    return np.array(out).T
for a,b in [('asis_Delay_Mix_-_100.0000000','asis_Delay_Mix_-_0.0000000'),('asis_Delay_Feedback_-_90','asis_Delay_Feedback_-_0'),('asis_Reverb_Mix_-_100.0000000','asis_Reverb_Mix_-_0.0000000')]:
    h=wetir(a,b); m=np.sqrt(np.mean(h**2,1)); 
    # smooth envelope 5 ms
    k=np.ones(240)/240; e=np.sqrt(np.convolve(m**2,k,'same')); e=20*np.log10(e/e.max()+1e-9)
    pk,_=find_peaks(e,height=-20,distance=2400)
    print('   peaks (ms after the dry, dB):',[(round((p-200)/48,1),round(e[p],1)) for p in pk[:10]])
    lr=[np.sqrt(np.mean(h[:,c]**2)) for c in range(2)]; print('   L/R energy %.1f / %.1f dB'%tuple(20*np.log10(np.array(lr)/max(lr))))
