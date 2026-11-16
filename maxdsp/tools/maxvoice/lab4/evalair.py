import numpy as np,subprocess,pickle,sys
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; R="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/"
feat=pickle.load(open('feat.pkl','rb'))[0]
def ld(p,t=35):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t),'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
def bands(x):
    f,p=welch(x,sr,nperseg=8192); L=lufs(x)
    return [10*np.log10(np.sum(p[(f>=a)&(f<b)])+1e-20)-L for a,b in [(2000,4500),(4500,8000),(8000,12000),(12000,16000),(16000,20000)]]
exes=sys.argv[1:]
rows={'input':[],'Instinct':[]}; rows.update({e:[] for e in exes})
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('a_in.f32')
    rows['input'].append(bands(x.astype(np.float64)[int(1.5*sr):]))
    rows['Instinct'].append(bands(ld(R+f'm_Vocal_{i}.wav',45)[10454+int(1.5*sr):10454+30*sr].astype(np.float64)))
    for e in exes:
        a=e.split(':'); subprocess.run(['./'+a[0],'a_in.f32','a_out.f32',str(feat[i]['f10']),'2']+a[1:],check=True)
        rows[e].append(bands(np.fromfile('a_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]))
print('dB re loudness      2-4.5k  4.5-8k  8-12k  12-16k  16-20k')
for n,r in rows.items(): print(f'{n:18s}',' '.join(f'{v:7.1f}' for v in np.mean(r,0)))
