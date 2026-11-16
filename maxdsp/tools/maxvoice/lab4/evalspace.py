# SPACE vs the reference's FX on the Lab's voice.wav (15 s voice, then silence): the tail after the voice (level 0.3 s after
# it re the voice, decay slope 0.3 - 2.5 s -> RT60, side / mid), and the wet under the voice while it sings (ours: exact,
# output minus the output with SPACE off; both: side / mid while singing).
import numpy as np,subprocess
sr=48000; L=10454
P="/mnt/user-data/uploads/Plugin Lab/"
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
def tail(y,t0=15*sr):
    m=y.mean(1); s=(y[:,0]-y[:,1])/2; w=int(0.05*sr)
    env=np.array([np.mean(m[i:i+w]**2) for i in range(t0,len(m)-w,w)]); envdb=10*np.log10(env+1e-20)
    ref=10*np.log10(np.mean(m[sr*2:t0]**2)); t=np.arange(len(envdb))*0.05
    k=(t>0.3)&(t<2.5)&(envdb>envdb.max()-60); sl=np.polyfit(t[k],envdb[k],1)[0] if k.sum()>5 else 0
    sing=10*np.log10(np.mean(s[sr*2:t0]**2)/np.mean(m[sr*2:t0]**2))
    return envdb[6]-ref, (-60/sl if sl<0 else 0), 10*np.log10(np.mean(s[t0:t0+3*sr]**2)/np.mean(m[t0:t0+3*sr]**2)), sing
v=load(P+"_signals/voice.wav").mean(1)   # the Lab loops it to 15 s, then 3 s of silence
x=np.concatenate([np.tile(v,3)[:15*sr],np.zeros(3*sr)]).astype(np.float32); x.tofile('s_in.f32'); n=len(x)
ins=load(P+"Instinct 4b test/Instinct/asis_default/voice.wav")[L:]
print('                       tail 0.3 s | RT60  | side/mid tail | side/mid singing | wet under the voice')
a=tail(ins); print(f'{"reference default":22s} {a[0]:6.1f} dB  | {a[1]:4.1f} s | {a[2]:6.1f} dB     | {a[3]:6.1f} dB         |  -')
def ours(on,*args):
    subprocess.run(['./mvspace','s_in.f32','s_out.f32','120',str(on)]+[str(v) for v in args],check=True)
    return np.fromfile('s_out.f32',np.float32).reshape(-1,2).astype(np.float64)[1024:]   # ours: the spectral Tame's latency
off=ours(0)
import sys
for name,args in [('ours hall 1.8 duck 60',[60]),('ours hall 1.8 duck 0',[0]),('ours hall 3.1 duck 60',[60,3.1]),('ours plate 1.8 duck 60',[60,1.8,1])]:
    y=ours(1,*args); a=tail(y); w=(y-off).mean(1); m=off.mean(1)
    # wet under the voice: 100 ms blocks where the dry voice is within 20 dB of its loudest
    B=4800; e=np.array([np.mean(m[i:i+B]**2) for i in range(0,15*sr-B,B)]); we=np.array([np.mean(w[i:i+B]**2) for i in range(0,15*sr-B,B)])
    k=e>e.max()*0.01; under=10*np.log10(np.sum(we[k])/np.sum(e[k]))
    print(f'{name:22s} {a[0]:6.1f} dB  | {a[1]:4.1f} s | {a[2]:6.1f} dB     | {a[3]:6.1f} dB         | {under:6.1f} dB')
