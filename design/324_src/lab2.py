import numpy as np,subprocess,sys,os
from scipy.signal import welch,correlate
B="/mnt/user-data/uploads/Plugin Lab/Instinct 2 test/Instinct/"
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-ac','2','-ar','48000','-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).reshape(-1,2)
x=load("/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/Vocal 1.wav")
runs=['asis_Intensity_-_0%','asis_Intensity_-_25%','asis_Intensity_-_50%','asis_Intensity_-_100%','asis_Intensity_-_150%','asis_Match_Amount_-_0','asis_Match_Amount_-_25','asis_Match_Amount_-_50','asis_Match_Amount_-_75','asis_Match_Amount_-_100','asis_default','asis_default_again','asis_driven','asis_driven_hard']
sr=48000
xm=x.mean(1)
def stats(s):
    m=s.mean(1); side=(s[:,0]-s[:,1])/2
    rms=20*np.log10(np.sqrt(np.mean(m**2))+1e-12); pk=20*np.log10(np.max(np.abs(s))+1e-12)
    w=int(.4*sr); st=np.array([np.sqrt(np.mean(m[i:i+w]**2)) for i in range(0,len(m)-w,w//4)]); st=20*np.log10(st+1e-9); st=st[st>st.max()-30]
    lra=np.percentile(st,95)-np.percentile(st,10)
    sm=20*np.log10(np.sqrt(np.mean(side**2))/np.sqrt(np.mean(m**2))+1e-9)
    return rms,pk,pk-rms,lra,sm
fb=np.array([63,125,250,500,1000,2000,4000,8000,12000,16000])
def bands(s):
    f,p=welch(s.mean(1),sr,nperseg=8192); out=[]
    for c in fb:
        k=(f>c/2**.5)&(f<c*2**.5); out.append(10*np.log10(np.mean(p[k])+1e-20))
    return np.array(out)
res={}
for r in runs:
    y=load(B+r+'/voice.wav')
    n=min(len(y),len(x)); seg=sr*4
    c=correlate(y[sr:sr+seg,:].mean(1),xm[sr:sr+seg],'full',method='fft'); lag=np.argmax(np.abs(c))-(seg-1)
    xs=x[max(0,-lag):]; ys=y[max(0,lag):]; n=min(len(xs),len(ys)); xs,ys=xs[:n],ys[:n]
    tail_late=0
    res[r]=(lag,stats(ys),bands(ys)-bands(xs))
ix=stats(x[:len(x)]); print('input: rms %.1f pk %.1f crest %.1f LRA %.1f S/M %.1f'%ix)
print('run'.ljust(24),'lag  rms   pk   crest LRA  S/M |',' '.join(f'{c:>6}' for c in fb))
for r,(lag,s,b) in res.items():
    print(r.replace('asis_','').ljust(24),f'{lag:4d} %5.1f %5.1f %5.1f %4.1f %5.1f |'%s,' '.join(f'{v:6.1f}' for v in b))
