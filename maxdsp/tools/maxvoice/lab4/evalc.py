import numpy as np,subprocess,json,pickle,sys
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"
feat=pickle.load(open('feat.pkl','rb'))[0]; base=json.load(open('baseline.json'))
args=sys.argv[1:]
def ld(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t','35','-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
res={}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('b_in.f32')
    subprocess.run(['./mvc','b_in.f32','b_out.f32',str(feat[i]['f10'])]+args[:1],check=True,capture_output=True)
    y=np.fromfile('b_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]
    res[str(i)]=metrics(y)
json.dump(res,open('ours.json','w'))
keys=[('lufs','loudness LUFS'),('lra','loudness range LU'),('res','resonance dB'),('sibpk','s peaks dB'),('air','air (normal top) dB'),('rumble','<80 Hz dB')]
for k,lab in keys:
    a=np.array([base[str(i)]['ins'][k] for i in range(1,20)]); b=np.array([res[str(i)][k] for i in range(1,20)])
    better=np.sum(b<a) if k in ('res','sibpk','rumble') else None
    print(f'{lab:18s} Instinct mean {a.mean():6.1f} sd {a.std():4.1f} worst {a.max() if k!="lufs" else a.min():6.1f} | ours mean {b.mean():6.1f} sd {b.std():4.1f} worst {b.max() if k!="lufs" else b.min():6.1f}'+(f'  lower on {better}/19' if better is not None else '')+(f'  LRA min {b.min():.1f}' if k=='lra' else ''))
for who,src in [('Instinct',lambda i: base[str(i)]['ins']),('ours',lambda i: res[str(i)])]:
    T=np.array([np.array(src(i)['ltas'])-src(i)['lufs'] for i in range(1,20)]); m=T.mean(0)
    print(f'tone spread {who}: {np.sqrt(np.mean((T-m)**2)):.2f} dB rms')
