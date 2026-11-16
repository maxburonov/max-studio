import numpy as np,subprocess,json
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; R="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/"
def ld(p,mono=True,t=30):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t+5),'-ac','1' if mono else '2','-ar','48000','-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).astype(np.float64)
res={}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]
    y=ld(R+f'm_Vocal_{i}.wav')[10454:10454+len(x)]
    y=y[int(1.5*sr):]; x2=x[int(1.5*sr):len(y)+int(1.5*sr)]   # the first 1.2 s of Instinct are unprocessed: left out of both
    res[i]=dict(inp=metrics(x2),ins=metrics(y))
json.dump(res,open('baseline.json','w'))
def show(key):
    a=np.array([res[i]['inp'][key] for i in res]); b=np.array([res[i]['ins'][key] for i in res]); return a,b
for k,lab in [('lufs','loudness LUFS'),('lra','loudness range LU'),('res','strongest resonance dB'),('sib','sibilance peak dB'),('rumble','below 80 Hz dB')]:
    a,b=show(k); print(f'{lab:24s} input mean {a.mean():6.1f} sd {a.std():4.1f} | Instinct mean {b.mean():6.1f} sd {b.std():4.1f}  (worst {b.max() if k!="lufs" else b.min():.1f})')
for who in ['inp','ins']:
    T=np.array([np.array(res[i][who]['ltas'])-res[i][who]['lufs'] for i in res]); m=T.mean(0)
    print(f'tone spread across voices ({who}): {np.sqrt(np.mean((T-m)**2)):.2f} dB rms (1/3 oct, 100 Hz-12 kHz)')
