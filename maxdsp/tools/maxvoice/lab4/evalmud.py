import numpy as np,subprocess,pickle,sys
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; R="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/"
feat=pickle.load(open('feat.pkl','rb'))[0]
def ld(p,t=35):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t),'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
exe=sys.argv[1]
rows={'input':[],'Instinct':[],exe:[]}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('u_in.f32')
    ins=ld(R+f'm_Vocal_{i}.wav',45)[10454+int(1.5*sr):10454+30*sr].astype(np.float64)
    subprocess.run(['./'+exe,'u_in.f32','u_out.f32',str(feat[i]['f10']),'2'],check=True)
    y=np.fromfile('u_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]
    xi=x.astype(np.float64)[int(1.5*sr):]
    for n,s in [('input',xi),('Instinct',ins),(exe,y)]: rows[n].append(mudmoments(s)+(tres(s),air(s)))
print('                 mud median (body) | mud p90 (boom moments) | boom over its own body | moment res | air')
for n,r in rows.items():
    r=np.array(r); print(f'{n:12s}     {r[:,0].mean():+6.1f} dB          | {r[:,1].mean():+6.1f} dB              | {r[:,2].mean():5.2f} dB (worst {r[:,2].max():.1f}) | {r[:,3].mean():.2f} | {r[:,4].mean():.1f}')
