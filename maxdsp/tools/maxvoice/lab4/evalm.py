import numpy as np,subprocess,json,pickle,sys
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; R="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/"
feat=pickle.load(open('feat.pkl','rb'))[0]
def ld(p,t=35):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t),'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
keys=['tres','res','air','sibpk','lufs']
M={'Instinct':{},'static':{},'dynamic':{},'spectral':{}}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('m_in.f32')
    ins=ld(R+f'm_Vocal_{i}.wav',45)[10454+int(1.5*sr):10454+30*sr].astype(np.float64)
    M['Instinct'][i]={k:f(ins) for k,f in [('tres',tres),('res',resonance),('air',air),('sibpk',sibpeak),('lufs',lufs)]}
    for mode,name in [(0,'static'),(1,'dynamic'),(2,'spectral')]:
        subprocess.run(['./mvm','m_in.f32','m_out.f32',str(feat[i]['f10']),str(mode)],check=True)
        y=np.fromfile('m_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]
        M[name][i]={k:f(y) for k,f in [('tres',tres),('res',resonance),('air',air),('sibpk',sibpeak),('lufs',lufs)]}
json.dump(M,open('modes.json','w'))
print('                 moment res p90 | long-term res | air  | s peaks | beats Instinct on moment res')
for n in M:
    a=lambda k: np.mean([M[n][i][k] for i in range(1,20)])
    b=sum(M[n][i]['tres']<M['Instinct'][i]['tres'] for i in range(1,20))
    print(f'{n:10s}       {a("tres"):5.2f} dB        | {a("res"):5.2f} dB      | {a("air"):5.1f} | {a("sibpk"):6.1f}  | {b}/19')
