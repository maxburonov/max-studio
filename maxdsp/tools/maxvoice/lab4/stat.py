import numpy as np,subprocess
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4 test/Instinct/asis_default/learn/"; sr=48000; L=10454
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
ins=np.arange(-48,1,3)
trim={1:-3.2,2:-2.9,6:2.6,11:-3.5}
print('in dBFS   '+' '.join(f'{v:6d}' for v in ins))
for sig in ['levels','levels_100hz']:
  for v in [1,2,6,11]:
    try: y=load(B+f'm_Vocal_{v} signals/{sig}.wav')[:,0]
    except Exception: continue
    if len(y)==0: continue
    out=[]
    for k in range(len(ins)):
        a=L+int((k*0.4+0.15)*sr); b=a+int(0.2*sr); out.append(20*np.log10(np.sqrt(2*np.mean(y[a:b]**2))+1e-12))
    out=np.array(out)
    print(f'{sig[:9]:9s} V{v:<2d} gain '+' '.join(f'{o-i:+6.1f}' for o,i in zip(out,ins)),f' trim {trim[v]:+.1f}')
