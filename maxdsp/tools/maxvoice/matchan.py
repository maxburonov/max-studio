import numpy as np,subprocess
from scipy.signal import welch
U="/mnt/user-data/uploads/Plugin Lab/"; SR=48000; LAT=10462
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).astype(np.float64)
fb=np.geomspace(60,16000,120)
def ltas(s):
    # active frames only (voice), Welch, 1/6-octave smoothing on a log grid
    f,p=welch(s,SR,nperseg=4096,noverlap=2048)
    out=[]
    for c in fb:
        k=(f>c*2**(-1/12))&(f<c*2**(1/12)); out.append(10*np.log10(np.mean(p[k])+1e-20))
    o=np.array(out); return o-np.interp(1000,fb,o)
ins=[];outs=[]
for k in range(1,6):
    x=load(U+f'Instinct 1 test/_signals/m_Vocal_{k}.wav'); y=load(U+f'Instinct 2 test/Instinct/asis_default/m_Vocal_{k}.wav')[LAT:LAT+len(x)]
    ins.append(ltas(x)); outs.append(ltas(y))
ins=np.array(ins); outs=np.array(outs); ch=outs-ins
v1=load(U+'Instinct 1 test/_signals/voice.wav')[:15*SR]
m0=load(U+'Instinct 2 test/Instinct/asis_Match_Amount_-_0/voice.wav')[LAT:LAT+15*SR]
m100=load(U+'Instinct 2 test/Instinct/asis_Match_Amount_-_100/voice.wav')[LAT:LAT+15*SR]
M1=ltas(m100)-ltas(m0); static=ltas(m0)-ltas(v1)
mk=(ch-static)/0.7; T=ins+mk
sel=[np.argmin(abs(fb-q)) for q in [100,200,400,800,1600,3200,6400,12800]]
np.set_printoptions(precision=1,suppress=True,linewidth=160)
print('freqs      ',np.round(fb[sel]))
print('input spread (std across 5 vocals)  ',ins.std(0)[sel], ' mean',ins.std(0)[15:110].mean().round(2))
print('output spread                        ',outs.std(0)[sel],' mean',outs.std(0)[15:110].mean().round(2))
print('implied target spread                ',T.std(0)[sel],' mean',T.std(0)[15:110].mean().round(2))
print('target mean (dB re 1k)               ',T.mean(0)[sel])
print('vocal1: match curve (100-0)          ',M1[sel])
print('vocal1: implied full match from default',mk[0][sel])
np.save('/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/matchan.npy',dict(fb=fb,ins=ins,outs=outs,static=static,M1=M1,T=T))
