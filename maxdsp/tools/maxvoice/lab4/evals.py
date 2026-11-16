import numpy as np,subprocess,json
exec(open('quality.py').read())
V="/mnt/user-data/uploads/Plugin Lab/Vocals/"
def ld(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32)
modes=[('whole',0),('first',15),('first',20),('spread',15),('spread',20)]
R={m:{} for m in modes}; L={m:{} for m in modes}
voices=[i for i in range(1,20) if i not in (14,15,17)]
for i in voices:
    x=ld(V+f'Vocal {i}.wav'); x.tofile('s_in.f32')
    p10=float(subprocess.run(['./p10','s_in.f32','48000'],capture_output=True,text=True).stdout)
    for m in modes:
        o=subprocess.run(['./mvs','s_in.f32','s_out.f32',str(p10),m[0],str(m[1])],capture_output=True,text=True).stdout.split()
        y=np.fromfile('s_out.f32',np.float32).astype(np.float64)
        R[m][i]=dict(lufs=lufs(y),lra=lra(y),res=resonance(y),sibpk=sibpeak(y),air=air(y))
        L[m][i]=[float(v) for v in o[1:5]]
    print('voice',i,'done',flush=True)
print('learnt from         | out LUFS mean / worst error | LRA | resonance | s peaks | air | trim diff vs whole | out-gain diff')
for m in modes:
    lu=np.array([R[m][i]['lufs'] for i in voices]); tr=np.array([L[m][i][0]-L[('whole',0)][i][0] for i in voices]); og=np.array([L[m][i][3]-L[('whole',0)][i][3] for i in voices])
    g=lambda k: np.mean([R[m][i][k] for i in voices])
    print(f'{m[0]:6s} {m[1]:2d} s        | {lu.mean():6.2f} / {np.max(abs(lu+18)):4.1f} dB          | {g("lra"):.1f} | {g("res"):.2f}      | {g("sibpk"):.1f}  | {g("air"):.1f} | {np.sqrt(np.mean(tr**2)):.1f} dB rms | {np.sqrt(np.mean(og**2)):.1f} dB rms')
