import numpy as np,subprocess,sys
from scipy.signal import welch,correlate
S="/mnt/user-data/uploads/Plugin Lab/Instinct 1 test/_signals/"
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4 test/Instinct/asis_default/"
sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
x=load(S+'m_Vocal_1.wav')
def lagof(y,x):
    seg=sr*6; a=x[sr*5:sr*5+seg].mean(1); b=y[sr*5:sr*5+seg+sr].mean(1)
    c=correlate(b,a,'valid',method='fft'); return int(np.argmax(np.abs(c)))
fb=[63,125,250,500,1000,2000,4000,8000,12000,16000]
def bands(s):
    f,p=welch(s,sr,nperseg=8192); return np.array([10*np.log10(np.mean(p[(f>c/2**.5)&(f<c*2**.5)])+1e-20) for c in fb])
def rms(v): return 20*np.log10(np.sqrt(np.mean(v**2))+1e-12)
def crest(v): return 20*np.log10(np.max(np.abs(v))+1e-12)-rms(v)
def lra(m):
    w=int(.4*sr); st=np.array([np.sqrt(np.mean(m[i:i+w]**2)) for i in range(0,len(m)-w,w//4)]); st=20*np.log10(st+1e-9); st=st[st>st.max()-30]
    return np.percentile(st,95)-np.percentile(st,10)
def linres(y,r):
    # best linear (FIR via spectral division, 1/3 oct smoothed magnitude+phase) residual: how much is NOT a fixed EQ
    n=len(r); N=1<<int(np.ceil(np.log2(n)))
    R=np.fft.rfft(r,N); Y=np.fft.rfft(y,N)
    # Wiener per 64-bin block
    H=np.zeros_like(R); k=256
    for i in range(0,len(R),k):
        a=R[i:i+k]; b=Y[i:i+k]; H[i:i+k]=np.sum(b*np.conj(a))/(np.sum(np.abs(a)**2)+1e-20)
    e=np.fft.irfft(Y-H*R,N)[:n]
    return rms(e)-rms(y)
ref=None
names=['all off','EQ','Compress','Gate','Smooth','De-ess','Excite','Width','Air','Delay','Reverb','Tune','FX']
out={}
for nm in names+['../m_Vocal_1','../../m_Vocal_1']:
    p=B+'learn/m_Vocal_1 modules/'+nm+'.wav' if not nm.startswith('..') else (B+'learn/m_Vocal_1.wav' if nm=='../m_Vocal_1' else B+'m_Vocal_1.wav')
    y=load(p); L=lagof(y,x); y=y[L:L+len(x)]; n=min(len(y),len(x)); y=y[:n]; xx=x[:n]
    out[nm]=(L,y)
off=out['all off'][1]
print('input rms %.1f crest %.1f LRA %.1f'%(rms(x.mean(1)),crest(x.mean(1)),lra(x.mean(1))))
print('module'.ljust(16),'lag   rms  crest LRA  S/M  nonlin |',' '.join(f'{c:>6}' for c in fb),' (bands: vs all off)')
bo=bands(off.mean(1))
for nm,(L,y) in out.items():
    m=y.mean(1); s=(y[:,0]-y[:,1])/2
    sm=rms(s)-rms(m)
    nl=linres(m,off.mean(1)[:len(m)])
    print(nm.ljust(16),f'{L:5d} {rms(m):5.1f} {crest(m):5.1f} {lra(m):4.1f} {sm:6.1f} {nl:6.1f} |',' '.join(f'{v:6.1f}' for v in bands(m)-bo))
print('all off vs input bands:',' '.join(f'{v:6.1f}' for v in bo-bands(x.mean(1))), ' rms diff %.2f'%(rms(off.mean(1))-rms(x.mean(1))))
