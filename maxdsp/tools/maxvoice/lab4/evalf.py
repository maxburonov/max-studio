import numpy as np,subprocess,pickle,sys
PK=sys.argv[1] if len(sys.argv)>1 else '9'
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; R="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/"
feat=pickle.load(open('feat.pkl','rb'))[0]
def ld(p,t=35):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t),'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
def band(x,lo,hi):
    f,p=welch(x,sr,nperseg=8192); return 10*np.log10(np.sum(p[(f>=lo)&(f<hi)])+1e-20)
def full(x):   # body / warmth: 150-500 Hz against 1-4 kHz (the voice's presence)
    return band(x,150,500)-band(x,1000,4000)
def plr(x):    # how dense / strong: true-ish peak (99.9th pct of |x|) over the loudness - lower = denser
    return 20*np.log10(np.percentile(np.abs(x),99.9)+1e-12)-lufs(x)
def change(x,y):   # how much the tone was changed (1/3 oct, 100 Hz-10 kHz, level-matched), rms dB - "natural" = moderate
    a=ltas(x)-lufs(x); b=ltas(y)-lufs(y); return float(np.sqrt(np.mean((a-b)**2)))
rows={'input':[], 'Instinct':[], 'Max Voice':[]}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('f_in.f32')
    ins=ld(R+f'm_Vocal_{i}.wav',45)[10454+int(1.5*sr):10454+30*sr].astype(np.float64)
    subprocess.run(['./mvm','f_in.f32','f_out.f32',str(feat[i]['f10']),'2',PK],check=True)
    y=np.fromfile('f_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]
    xi=x.astype(np.float64)[int(1.5*sr):]
    for n,s in [('input',xi),('Instinct',ins),('Max Voice',y)]:
        rows[n].append((full(s),plr(s),lra(s),change(xi,s)))
print('peak ceiling over loudness:',PK,'dB'); print('              body 150-500 Hz re 1-4k | peak over loudness (lower = denser) | LRA | tone changed')
for n,r in rows.items():
    r=np.array(r); print(f'{n:10s}    {r[:,0].mean():+6.1f} dB (sd {r[:,0].std():.1f})          | {r[:,1].mean():5.1f} dB (worst {r[:,1].max():.1f})            | {r[:,2].mean():.1f} | {r[:,3].mean():.1f} dB')
