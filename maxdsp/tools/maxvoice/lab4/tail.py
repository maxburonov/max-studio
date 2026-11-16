import numpy as np,subprocess,os
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; sr=48000; L=10454
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
for grp in ['Reverb_Decay','Reverb_Size','Reverb_Pre-delay','Reverb_Mode','Reverb_Duck','Delay_Feedback','Delay_Mode','default']:
    for nm in sorted(n for n in os.listdir(B) if n.startswith('asis_'+grp) and os.path.exists(B+n+'/voice.wav')):
        y=load(B+nm+'/voice.wav')[L:]; m=y.mean(1); s=(y[:,0]-y[:,1])/2
        t0=15*sr  # the voice ends here
        w=int(0.05*sr); env=np.array([np.mean(m[i:i+w]**2) for i in range(t0,len(m)-w,w)]); envdb=10*np.log10(env+1e-20)
        ref=10*np.log10(np.mean(m[sr*2:t0]**2))
        t=np.arange(len(envdb))*0.05
        k=(t>0.3)&(t<2.5)&(envdb>envdb.max()-60)
        sl=np.polyfit(t[k],envdb[k],1)[0] if k.sum()>5 else 0
        print(f'{nm[5:]:26s} tail at 0.3 s {envdb[6]-ref:6.1f} dB re voice, decay {sl:6.1f} dB/s  (RT60 ~{-60/sl if sl<0 else 0:4.1f} s)  side/mid tail {10*np.log10(np.mean(s[t0:]**2)/np.mean(m[t0:]**2)):5.1f} dB')
