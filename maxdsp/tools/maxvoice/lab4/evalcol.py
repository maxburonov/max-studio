# COLOR on 19 voices (30 s): what it adds (on - off, dB under the voice), and what it changes: loudness, peak over loudness,
# "s" peaks, air, moment resonance. Off = drive 0.
import numpy as np,subprocess,pickle
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"
feat=pickle.load(open('feat.pkl','rb'))[0]
def ld(p,t=35):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t',str(t),'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
cfg=[('off',0,2),('console 20',20,2),('tube 20',20,0),('tape 20',20,1),('console 60',60,2),('tube 100',100,0)]
rows={c[0]:[] for c in cfg}
for i in range(1,20):
    x=ld(V+f'Vocal {i}.wav')[:30*sr]; x.tofile('c_in.f32'); outs={}
    for n,d,m in cfg:
        subprocess.run(['./mvcol','c_in.f32','c_out.f32',str(feat[i]['f10']),'2',str(d),str(m)],check=True)
        outs[n]=np.fromfile('c_out.f32',np.float32).astype(np.float64)[int(1.5*sr):]
    off=outs['off']
    for n,y in outs.items():
        g=np.sum(y*off)/np.sum(off*off); add=10*np.log10(np.mean((y-g*off)**2)/np.mean((g*off)**2)+1e-30)
        L=lufs(y); plr=20*np.log10(np.max(np.abs(y)))-L
        rows[n].append((add,L,plr,sibpeak(y),air(y),tres(y)))
print('              added  | LUFS   | peak-loud | s peaks | air    | moment res')
for n,r in rows.items():
    r=np.array(r); print(f'{n:12s} {r[:,0].mean():6.1f} | {r[:,1].mean():6.2f} | {r[:,2].mean():6.2f}    | {r[:,3].mean():6.2f}  | {r[:,4].mean():6.2f} | {r[:,5].mean():.2f}')
