import numpy as np,subprocess
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; S="/mnt/user-data/uploads/Plugin Lab/Instinct 1 test/_signals/"
sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
x=load(S+'sweep.wav')[:,0]
def ir(y):
    N=1<<int(np.ceil(np.log2(len(y)+len(x)))); X=np.fft.rfft(x,N); out=[]
    for c in range(2):
        Y=np.fft.rfft(y[:,c],N); H=Y*np.conj(X)/(np.abs(X)**2+1e-3*np.max(np.abs(X))**2); out.append(np.fft.irfft(H,N)[:sr*8])
    return np.array(out).T
for nm in ['asis_Delay_Mix_-_0.0000000','asis_Delay_Mix_-_100.0000000','asis_Delay_Feedback_-_90','asis_Reverb_Mix_-_0.0000000','asis_Reverb_Mix_-_100.0000000']:
    h=ir(load(B+nm+'/sweep.wav')); m=np.abs(h).max(1); p0=np.argmax(m)
    env=20*np.log10(m/m[p0]+1e-12)
    # echo peaks after the main one
    from scipy.signal import find_peaks
    pk,_=find_peaks(env[p0+200:],height=-45,distance=2000); pk=pk+p0+200
    print(nm,'main at',p0,'echoes (ms after main, dB L/R):',[(round((k-p0)/48,1),round(20*np.log10(abs(h[k,0])/m[p0]+1e-12),1),round(20*np.log10(abs(h[k,1])/m[p0]+1e-12),1)) for k in pk[:8]])
    for t in [0.1,0.3,0.5,1,2,3]:
        k=p0+int(t*sr); w=int(.05*sr); print('    energy %.1fs: %.1f dB'%(t,10*np.log10(np.mean(h[k:k+w]**2)/np.max(h**2)+1e-15)),end='')
    print()
