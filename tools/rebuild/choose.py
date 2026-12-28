import json,re,os,numpy as np,soundfile as sf,librosa
from joblib import Parallel,delayed
SR=32000;OFF=.13998;sp=60/109
R=[r for r in json.load(open('feat.json')) if 'midi' in r]
def seg(nm,b,l):
    y,sr=sf.read(f'/tmp/rb/{nm}.wav',start=int((OFF+b*sp-.004)*48000),frames=int(l*sp*48000));return librosa.resample(y.mean(1),orig_sr=48000,target_sr=SR)
def load(f,midi,to):
    y,sr=sf.read(f,always_2d=True);y=y.mean(1);y/=np.abs(y).max()+1e-9;k=np.where(np.abs(y)>.02)[0][0];y=y[k:k+int(3*sr)]
    r=2**((to-midi)/12);return librosa.resample(y,orig_sr=sr*r,target_sr=SR,res_type='linear') if False else np.interp(np.arange(0,len(y)-1,r*sr/SR),np.arange(len(y)),y)
F=librosa.filters.mel(sr=SR,n_fft=1024,n_mels=48,fmin=40,fmax=14000)
def pic(y,n):
    y=np.pad(y,(0,max(0,n-len(y))))[:n];S=F@np.abs(librosa.stft(y,n_fft=1024,hop_length=256))**2;L=10*np.log10(S+1e-9);return np.maximum(L,L.max()-50)-L.max()
def dist(r,refs,to,n):
    try:p=pic(load(r['f'],r['midi'],to),n)
    except Exception:return 99
    return np.mean([np.abs(p-q).mean() for q in refs])
def go(t,refs,to,rx,cond):
    n=len(refs[0]);refs=[pic(x,n) for x in refs]
    c=[r for r in R if re.search(rx,r['f'],re.I) and cond(r)]
    d=Parallel(2)(delayed(dist)(r,refs,to,n) for r in c);print('\n==',t,len(c))
    for x,r in sorted(zip(d,c),key=lambda q:q[0])[:7]: print(f"  {x:.1f} dB {os.path.basename(r['f'])[:60]:60} midi {r['midi']:.1f} t20 {r['t20']:.2f} corr {r['corr']:.2f} cent {r['cent']:.0f}")
ok=lambda r:r['att']<.07 and r.get('psd',9)<.25 and r['harm']>.75 and r['corr']>-.2 and r['voiced']>.35
go('BASS F#1',[seg('bass',(b-1)*4+k+.5,.5) for b in(17,25,65) for k in(0,1)],30,'bass',lambda r:ok(r) and 24<=r['midi']<43 and r['t20']>.18)
go('BELL C#6',[seg('keys',(b-1)*4+k,.6) for b in(54,55,56) for k in(1.5,3.5)],85,'Synth Shot|SYNTH|Pluck|bell',lambda r:ok(r) and 66<=r['midi']<98)
go('LEAD A5',[seg('synth',(b-1)*4+1.5,1.2) for b in(41,107)],81,'Synth Shot|SYNTH',lambda r:ok(r) and 66<=r['midi']<90 and r['t20']>.35)
go('GUITAR C#5',[seg('guitar',(b-1)*4+2.25,.7) for b in(17,18,57)],73,'guitar',lambda r:ok(r) and 45<=r['midi']<80)
go('PLUCK/STAB A3',[seg('synth',(b-1)*4+k,.45) for b in(9,17) for k in(.5,1.5)],57,'Synth Shot|SYNTH|Pluck',lambda r:ok(r) and 50<=r['midi']<76 and r['t20']<.9)
D=[r for r in json.load(open('feat.json'))]
def hat(t,rx,ref,l,cond=lambda r:1):
    n=int(l*SR);q=[pic(seg('drums',b,2)[:n],n) for b in ref];o=[]
    for r in D:
        if re.search(rx,r['f'],re.I) and cond(r):
            y,sr=sf.read(r['f'],always_2d=True);y=y.mean(1);y/=np.abs(y).max();k=np.where(np.abs(y)>.05)[0][0];y=np.interp(np.arange(0,len(y)-k-1,sr/SR)+k,np.arange(len(y)),y)
            o.append((np.mean([np.abs(pic(y,n)-z)[22:].mean() for z in q]),os.path.basename(r['f']),r['t20'],r['cent']))
    print('\n==',t);[print('  %.1f %s t20 %.2f cent %.0f'%x) for x in sorted(o)[:5]]
hat('HAT closed','Closed Hihat|closed',[(b-1)*4+k+.5 for b in(10,12,14) for k in(0,2)],.09,lambda r:r['t20']<.12)
hat('CLAP','Claps|CLAP MAX',[(b-1)*4+k for b in(10,12,14) for k in(1,3)],.2,lambda r:r['t20']<.4)
hat('SHAKER','Shaker',[(b-1)*4+k+.5 for b in(10,12) for k in(0,2)],.1,lambda r:r['t20']<.4)
