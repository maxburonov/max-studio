import numpy as np,soundfile as sf,librosa,glob,os,json,re,sys
from joblib import Parallel,delayed
def one(f):
    try: y,sr=sf.read(f,always_2d=True)
    except Exception: return None
    w=np.abs(y).max()
    if w<1e-4 or len(y)<sr*.03: return None
    m=y.mean(1);corr=float(np.corrcoef(y[:,0],y[:,-1])[0,1]) if y.shape[1]>1 else 1
    m=m/np.abs(m).max();k=np.where(np.abs(m)>.02)[0][0];m=m[k:]
    h=int(.005*sr);n=len(m)//h;e=np.sqrt((m[:n*h].reshape(n,h)**2).mean(1))+1e-9;p=int(e.argmax());d=20*np.log10(e/e.max())
    t20=next((i-p for i in range(p,n) if d[i:].max()<-20),n-p)*.005
    s=np.abs(np.fft.rfft(m[:sr]*1.0))**2;fr=np.fft.rfftfreq(len(m[:sr]),1/sr);c=float((s*fr).sum()/s.sum())
    r=dict(f=f,dur=len(m)/sr,att=p*.005,t20=t20,cent=c,corr=corr,hf=float(s[fr>8000].sum()/s.sum()))
    if len(m)>sr*.12:
        z=librosa.resample(m[:int(1.2*sr)],orig_sr=sr,target_sr=16000)
        try:
            f0,v,pr=librosa.pyin(z,fmin=30,fmax=1500,sr=16000,frame_length=2048,hop_length=256,fill_na=np.nan)
            g=f0[~np.isnan(f0)]
            if len(g)>3: q=69+12*np.log2(g/440);r.update(midi=float(np.median(q)),psd=float(np.percentile(q,80)-np.percentile(q,20)),voiced=float(len(g)/len(f0)))
        except Exception: pass
        # polyphony hint: energy not on the harmonics of f0
        if 'midi' in r:
            ff=440*2**((r['midi']-69)/12);x=fr/ff;hm=(np.abs(x-np.round(x))<.04)&(x>.5);r['harm']=float(s[hm].sum()/s[fr>30].sum())
    return r
fs=sorted({os.path.basename(f):f for f in glob.glob('/tmp/rb/lib/**/*.wav',recursive=True)}.values())
R=[x for x in Parallel(2)(delayed(one)(f) for f in fs) if x];json.dump(R,open('/tmp/rb/feat.json','w'));print(len(R))
