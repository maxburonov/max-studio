# One-shot drum measurements: length, fundamental and its glide, decay, band balance, noise share, stereo.
# usage: drumfit.py file ...   (wav / aif via ffmpeg). Used to build Max Synth drum kits to reference one-shots (measurements only).
import sys,subprocess,numpy as np
def load(fn):
    raw=subprocess.run(['ffmpeg','-v','error','-i',fn,'-f','f32le','-ac','2','-ar','48000','-'],capture_output=True).stdout
    x=np.frombuffer(raw,'<f4').reshape(-1,2).astype(float); return x[:,0],x[:,1],48000
def zc(seg,sr):
    s=np.sign(seg-seg.mean()); n=np.sum(s[1:]!=s[:-1]); return n/2/(len(seg)/sr) if len(seg) else 0
def measure(fn):
    L,R,sr=load(fn); M=0.5*(L+R); e=np.abs(M); pk=e.max()
    if pk<1e-4: return None
    i0=np.argmax(e>pk*0.05); M=M[i0:]; L=L[i0:]; R=R[i0:]; e=e[i0:]
    w=int(0.005*sr); env=np.sqrt(np.convolve(M**2,np.ones(w)/w,'same')); ip=np.argmax(env)
    def tdrop(db): b=np.where(env[ip:]<env[ip]*10**(-db/20))[0]; return 1000*b[0]/sr if len(b) else float('nan')
    n=min(len(M),int(0.4*sr)); x=M[:n]; S=np.abs(np.fft.rfft(x*np.hanning(n),1<<16))**2; fr=np.fft.rfftfreq(1<<16,1/sr)
    b=lambda lo,hi: 10*np.log10(S[(fr>=lo)&(fr<hi)].sum()/S.sum()+1e-12)
    low=(fr>25)&(fr<300); f0=fr[low][np.argmax(S[low])]
    lp=np.convolve(M,np.ones(40)/40,'same')   # crude low-pass (~600 Hz) before counting crossings of the body
    g=[zc(lp[int(a*sr):int(b_*sr)],sr) for a,b_ in ((0,.008),(.008,.02),(.02,.05),(.05,.1),(.1,.2))]
    side=10*np.log10(((L-R)**2).sum()/(((L+R)**2).sum()+1e-20)+1e-12)
    return dict(len_ms=1000*len(M)/sr,peak=pk,attack_ms=1000*ip/sr,t10=tdrop(10),t20=tdrop(20),t40=tdrop(40),f0=f0,glide=g,centroid=(S*fr).sum()/S.sum(),
                bands=[b(20,60),b(60,120),b(120,300),b(300,1000),b(1000,4000),b(4000,8000),b(8000,12000),b(12000,24000)],side=side)
if __name__=='__main__':
    print('bands: 20-60 | 60-120 | 120-300 | 300-1k | 1-4k | 4-8k | 8-12k | 12k+   (dB re total, first 0.4 s)')
    for f in sys.argv[1:]:
        m=measure(f)
        if not m: print(f,'silent'); continue
        print(f"{f.split('/')[-1][:34]:34s} len {m['len_ms']:5.0f} ms  peak@{m['attack_ms']:4.1f} ms  -10/-20/-40 dB after {m['t10']:4.0f}/{m['t20']:4.0f}/{m['t40']:4.0f} ms  f0 {m['f0']:5.0f} Hz  centroid {m['centroid']:6.0f}  side/mid {m['side']:5.1f}")
        print('      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: '+' '.join(f'{v:.0f}' for v in m['glide'])+'   bands: '+' '.join(f'{v:.0f}' for v in m['bands']))
